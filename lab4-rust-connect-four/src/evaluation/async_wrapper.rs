use std::{sync::Arc, thread};

use futures::future::join_all;

use crate::{Play, Player, ThreadPool, game::board::Board};

use super::{AsyncEvaluator, EstimationResult, SyncEvaluator};

/// A wrapper around a [`SyncEvaluator`] to make it [`AsyncEvaluator`] using a thread pool
#[derive(Debug, Clone)]
pub struct BlockingTaskWrapper<T: SyncEvaluator> {
    evaluator: Arc<T>,
    thread_pool: Arc<ThreadPool>,
}

impl<T: SyncEvaluator> From<T> for BlockingTaskWrapper<T> {
    fn from(value: T) -> Self {
        Self {
            evaluator: value.into(),
            thread_pool: Arc::new(ThreadPool::new(
                thread::available_parallelism().map_or(1, usize::from),
            )),
        }
    }
}

impl<T: SyncEvaluator + Send + Sync + Clone + 'static> AsyncEvaluator for BlockingTaskWrapper<T> {
    async fn evaluate(
        &self,
        board: std::sync::Arc<Board>,
        player: Player,
    ) -> (Play, EstimationResult) {
        let legal_move = board.legal_moves(player);

        let move_evaluation: Vec<_> = legal_move
            .into_iter()
            .map(|(idx, b, e)| {
                let player = player.other();
                let evaluator = self.evaluator.clone();
                self.thread_pool.execute(move || match e {
                    Some(e) => (idx, EstimationResult::Full(e)),
                    None => (idx, evaluator.evaluate(&b, player).1),
                })
            })
            .collect();

        let move_evaluation = join_all(move_evaluation).await;

        let best = EstimationResult::best_for(&move_evaluation, player);
        (Play::try_from((best.0, player)).unwrap(), best.1)
    }
}
