use std::{collections::BTreeMap, sync::Arc};

use parking_lot::RwLock;

use crate::{End, Player, game::board::Board};

use super::KnowledgeCache;

type Cache = BTreeMap<(Board, Player), (usize, End)>;

#[derive(Debug, Clone)]
/// A thread safe implementation of the caches
pub struct KnowledgeCacheMultiThread {
    inner: Arc<RwLock<Cache>>,
}

impl KnowledgeCache for KnowledgeCacheMultiThread {
    fn lookup(&self, board_state: Board, player: Player) -> Option<(usize, End)> {
        self.inner.read().get(&(board_state, player)).copied()
    }
    fn remember(
        &self,
        board_state: Board,
        player: Player,
        best_choice: usize,
        projected_ending: End,
    ) {
        self.inner
            .write()
            .insert((board_state, player), (best_choice, projected_ending));
    }
    fn len(&self) -> usize {
        self.inner.read().len()
    }
    fn clean(&mut self) {
        self.inner.write().clear();
    }
}

impl Default for KnowledgeCacheMultiThread {
    fn default() -> Self {
        Self {
            inner: Arc::new(RwLock::new(BTreeMap::new())),
        }
    }
}
