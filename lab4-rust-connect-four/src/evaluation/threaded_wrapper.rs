use std::{sync::Arc, thread};

use crate::Play;

use super::{EstimationResult, SyncEvaluator};

/// A wrapper around a `SyncEvaluator` to make it multi-treaded
#[derive(Debug, Clone)]
pub struct ThreadedPolicy<T: SyncEvaluator> {
    eval: Arc<T>,
}

impl<T: SyncEvaluator> From<T> for ThreadedPolicy<T> {
    fn from(value: T) -> Self {
        Self { eval: value.into() }
    }
}

impl<T: SyncEvaluator + Sync + Send + Clone + 'static> SyncEvaluator for ThreadedPolicy<T> {
    fn evaluate(
        &self,
        board: &crate::game::board::Board,
        player: crate::Player,
    ) -> (Play, EstimationResult) {
        let handles: Vec<_> = board
            .legal_moves(player)
            .into_iter()
            .map(|(idx, board, end)| {
                let evaluator = self.eval.clone();
                thread::spawn(move || match end {
                    Some(end) => (idx, EstimationResult::Full(end)),
                    None => (idx, evaluator.evaluate(&board, player.other()).1),
                })
            })
            .collect();

        let move_evaluation: Vec<_> = handles
            .into_iter()
            .map(|handle| handle.join().unwrap())
            .collect();

        let best = EstimationResult::best_for(&move_evaluation, player);
        (Play::try_from((best.0, player)).unwrap(), best.1)
    }
}
