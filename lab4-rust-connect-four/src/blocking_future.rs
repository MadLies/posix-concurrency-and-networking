use std::{
    cell::Cell,
    thread::{self, JoinHandle},
};

pub struct BlockingFuture<R, F: FnOnce() -> R> {
    funct: Cell<Option<F>>,
    thread: Cell<Option<JoinHandle<R>>>,
}

impl<R, F: FnOnce() -> R> BlockingFuture<R, F> {
    pub fn new(f: F) -> Self {
        Self {
            funct: Cell::from(Some(f)),
            thread: Cell::default(),
        }
    }
}

impl<R: Send + Sync + 'static, F: FnOnce() -> R + Send + 'static> Future for BlockingFuture<R, F> {
    type Output = R;
    fn poll(
        self: std::pin::Pin<&mut Self>,
        cx: &mut std::task::Context<'_>,
    ) -> std::task::Poll<Self::Output> {
        if let Some(handle) = self.thread.take() {
            if handle.is_finished() {
                return std::task::Poll::Ready(handle.join().unwrap());
            }
            self.thread.set(Some(handle));
            cx.waker().wake_by_ref();
            return std::task::Poll::Pending;
        }

        let funct = self.funct.take().unwrap();
        let waker = cx.waker().clone();
        self.thread.set(Some(thread::spawn(move || {
            let result = funct();
            waker.wake();
            result
        })));
        std::task::Poll::Pending
    }
}
