use std::{
    fmt,
    future::Future,
    panic::{AssertUnwindSafe, catch_unwind, resume_unwind},
    pin::Pin,
    sync::{Arc, mpsc},
    task::{Context, Poll, Waker},
    thread::{self, JoinHandle},
};

use parking_lot::Mutex;

type Job = Box<dyn FnOnce() + Send + 'static>;

/// A fixed number of reusable threads for blocking calculations.
pub struct ThreadPool {
    sender: Option<mpsc::Sender<Job>>,
    workers: Vec<JoinHandle<()>>,
}

impl fmt::Debug for ThreadPool {
    fn fmt(&self, f: &mut fmt::Formatter<'_>) -> fmt::Result {
        f.debug_struct("ThreadPool")
            .field("workers", &self.workers.len())
            .finish()
    }
}

impl ThreadPool {
    /// Create a pool containing `n` reusable worker threads.
    pub fn new(n: usize) -> Self {
        assert!(n > 0, "a thread pool needs at least one worker");

        let (sender, receiver) = mpsc::channel::<Job>();
        let receiver = Arc::new(Mutex::new(receiver));
        let workers = (0..n)
            .map(|_| {
                let receiver = receiver.clone();
                thread::spawn(move || {
                    loop {
                        let job = {
                            let receiver = receiver.lock();
                            receiver.recv()
                        };
                        match job {
                            Ok(job) => job(),
                            Err(_) => break,
                        }
                    }
                })
            })
            .collect();

        Self {
            sender: Some(sender),
            workers,
        }
    }

    /// Add a calculation to the queue and return a future for its result.
    pub fn execute<F, X>(&self, f: F) -> impl Future<Output = X>
    where
        F: FnOnce() -> X + Send + 'static,
        X: Send + 'static,
    {
        let state = Arc::new(Mutex::new(TaskState::default()));
        let worker_state = state.clone();
        let job = Box::new(move || {
            let result = catch_unwind(AssertUnwindSafe(f));
            let waker = {
                let mut state = worker_state.lock();
                state.result = Some(result);
                state.waker.take()
            };
            if let Some(waker) = waker {
                waker.wake();
            }
        });

        if self
            .sender
            .as_ref()
            .expect("thread pool is shutting down")
            .send(job)
            .is_err()
        {
            panic!("thread pool workers stopped unexpectedly");
        }

        ThreadPoolFuture { state }
    }
}

impl Drop for ThreadPool {
    fn drop(&mut self) {
        self.sender.take();
        let current_thread = thread::current().id();
        for worker in self.workers.drain(..) {
            if worker.thread().id() != current_thread {
                let _ = worker.join();
            }
        }
    }
}

struct TaskState<X> {
    result: Option<thread::Result<X>>,
    waker: Option<Waker>,
}

impl<X> Default for TaskState<X> {
    fn default() -> Self {
        Self {
            result: None,
            waker: None,
        }
    }
}

struct ThreadPoolFuture<X> {
    state: Arc<Mutex<TaskState<X>>>,
}

impl<X> Future for ThreadPoolFuture<X> {
    type Output = X;

    fn poll(self: Pin<&mut Self>, cx: &mut Context<'_>) -> Poll<Self::Output> {
        let result = {
            let mut state = self.state.lock();
            match state.result.take() {
                Some(result) => Some(result),
                None => {
                    if state
                        .waker
                        .as_ref()
                        .is_none_or(|waker| !waker.will_wake(cx.waker()))
                    {
                        state.waker = Some(cx.waker().clone());
                    }
                    None
                }
            }
        };

        match result {
            Some(Ok(result)) => Poll::Ready(result),
            Some(Err(payload)) => resume_unwind(payload),
            None => Poll::Pending,
        }
    }
}

#[cfg(test)]
mod tests {
    use std::{
        panic::{AssertUnwindSafe, catch_unwind},
        sync::{
            Arc,
            atomic::{AtomicUsize, Ordering},
        },
        thread,
        time::Duration,
    };

    use futures::{executor::block_on, future::join_all};

    use super::ThreadPool;

    #[test]
    fn reuses_worker_threads() {
        let pool = ThreadPool::new(1);
        let first = block_on(pool.execute(|| thread::current().id()));
        let second = block_on(pool.execute(|| thread::current().id()));

        assert_eq!(first, second);
        assert_ne!(first, thread::current().id());
    }

    #[test]
    fn limits_concurrent_work() {
        let pool = ThreadPool::new(2);
        let active = Arc::new(AtomicUsize::new(0));
        let peak = Arc::new(AtomicUsize::new(0));
        let tasks = (0..8)
            .map(|_| {
                let active = active.clone();
                let peak = peak.clone();
                pool.execute(move || {
                    let current = active.fetch_add(1, Ordering::SeqCst) + 1;
                    peak.fetch_max(current, Ordering::SeqCst);
                    thread::sleep(Duration::from_millis(10));
                    active.fetch_sub(1, Ordering::SeqCst);
                })
            })
            .collect::<Vec<_>>();

        block_on(join_all(tasks));

        assert_eq!(peak.load(Ordering::SeqCst), 2);
    }

    #[test]
    fn forwards_panics_without_losing_worker() {
        let pool = ThreadPool::new(1);
        let panic = catch_unwind(AssertUnwindSafe(|| {
            block_on(pool.execute(|| panic!("calculation failed")));
        }));

        assert!(panic.is_err());
        assert_eq!(block_on(pool.execute(|| 42)), 42);
    }

    #[test]
    #[should_panic(expected = "a thread pool needs at least one worker")]
    fn rejects_empty_pool() {
        ThreadPool::new(0);
    }
}
