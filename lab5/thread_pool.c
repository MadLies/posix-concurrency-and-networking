#define _GNU_SOURCE
#include "thread_pool.h"
#include "utils.h"
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <unistd.h>

int pt_debug = 0;

typedef struct {
  thread_pool_t *thread_pool;
  int pool_thread_id;
  bool is_core;
} pool_thread_arg_t;

task_t *shutdown_task;
bool is_shutdown_task(task_t *task) { return (task->main == NULL); }

pool_thread_arg_t *pool_thread_arg_create(thread_pool_t *thread_pool,
                                          int pool_thread_id, bool is_core) {
  pool_thread_arg_t *arg =
      (pool_thread_arg_t *)malloc(sizeof(pool_thread_arg_t));
  arg->thread_pool = thread_pool;
  arg->pool_thread_id = pool_thread_id;
  arg->is_core = is_core;
  return arg;
}

thread_pool_t *thread_pool_create(int core_pool_size, int max_pool_size,
                                  long keep_alive_time,
                                  blocking_queue_t *blocking_queue) {
  thread_pool_t *thread_pool;
  thread_pool = (thread_pool_t *)malloc(sizeof(thread_pool_t));
  thread_pool->core_pool_size = core_pool_size;
  thread_pool->max_pool_size = max_pool_size;
  thread_pool->pool_size = 0;
  thread_pool->idle_threads = 0;
  thread_pool->keep_alive_time = keep_alive_time;
  thread_pool->blocking_queue = blocking_queue;
  thread_pool->shutdown = 0;
  pthread_mutex_init(&thread_pool->mutex, NULL);
  pthread_cond_init(&thread_pool->termination_cond, NULL);
  shutdown_task = task_create(NULL, NULL, NULL, 0, 0, 0);
  return thread_pool;
}

void *pool_thread_main(void *arg) {
  pool_thread_arg_t *pool_arg = (pool_thread_arg_t *)arg;
  thread_pool_t *thread_pool = pool_arg->thread_pool;
  int pool_thread_id = pool_arg->pool_thread_id;
  blocking_queue_t *blocking_queue = thread_pool->blocking_queue;
  bool is_core = pool_arg->is_core;

  set_current_thread_id(&pool_thread_id, is_core ? "core" : "temp");
  free(pool_arg);

  task_t *task;
  task_t *next_task;
  void *result;
  struct timespec expiration;
  bool shutdown;

  mtxprintf(pt_debug, "thread created\n");
  while (true) {
    pthread_mutex_lock(&thread_pool->mutex);
    thread_pool->idle_threads++;
    pthread_mutex_unlock(&thread_pool->mutex);

    if (is_core || thread_pool->keep_alive_time == FOREVER) {
      task = blocking_queue_get(blocking_queue);
    } else {
      clock_gettime(CLOCK_REALTIME, &expiration);
      add_millis_to_timespec(&expiration, thread_pool->keep_alive_time);
      task = blocking_queue_poll(blocking_queue, &expiration);
    }

    pthread_mutex_lock(&thread_pool->mutex);
    thread_pool->idle_threads--;

    if (task == NULL && thread_pool->shutdown) {
      pthread_mutex_unlock(&thread_pool->mutex);
      continue;
    }

    if (task == NULL) {
      thread_pool->pool_size--;
      mtxprintf(pt_debug, "thread terminated\n");
      pthread_cond_broadcast(&thread_pool->termination_cond);
      pthread_mutex_unlock(&thread_pool->mutex);
      return NULL;
    }

    pthread_mutex_unlock(&thread_pool->mutex);

    if (is_shutdown_task(task))
      break;

    if (task->ms_period > 0 || task->ms_delay > 0) {
      pthread_mutex_lock(&thread_pool->mutex);
      shutdown = thread_pool->shutdown;
      pthread_mutex_unlock(&thread_pool->mutex);

      if (shutdown) {
        task_destroy(task);
        break;
      }

      delay_until(&task->release);

      pthread_mutex_lock(&thread_pool->mutex);
      shutdown = thread_pool->shutdown;
      pthread_mutex_unlock(&thread_pool->mutex);

      if (shutdown) {
        task_destroy(task);
        break;
      }
    }

    result = task->main(task->arg);
    if (task->future != NULL)
      future_complete(task->future, result);

    if (task->ms_period > 0 || task->ms_delay > 0) {
      pthread_mutex_lock(&thread_pool->mutex);
      shutdown = thread_pool->shutdown;
      pthread_mutex_unlock(&thread_pool->mutex);

      if (shutdown) {
        task_destroy(task);
        break;
      }

      next_task = task_create(task->main, task->arg, NULL, 0,
                              task->ms_period, task->ms_delay);
      if (task->ms_period > 0) {
        next_task->release = task->release;
        add_millis_to_timespec(&next_task->release, task->ms_period);
      } else {
        clock_gettime(CLOCK_REALTIME, &next_task->release);
        add_millis_to_timespec(&next_task->release, task->ms_delay);
      }
      blocking_queue_put(blocking_queue, (void *)next_task);
    }

    task_destroy(task);
  }

  pthread_mutex_lock(&thread_pool->mutex);
  thread_pool->pool_size--;
  mtxprintf(pt_debug, "thread terminated\n");
  pthread_cond_broadcast(&thread_pool->termination_cond);
  pthread_mutex_unlock(&thread_pool->mutex);

  return NULL;
}

bool pool_thread_create(thread_pool_t *thread_pool, main_function_t main,
                        void *main_params, bool is_core) {
  pthread_t thread;
  pool_thread_arg_t *arg;
  int pool_thread_id;

  (void)main;
  (void)main_params;

  pthread_mutex_lock(&thread_pool->mutex);
  if (thread_pool->shutdown || thread_pool->pool_size >= thread_pool->max_pool_size) {
    pthread_mutex_unlock(&thread_pool->mutex);
    return false;
  }
  thread_pool->pool_size++;
  pool_thread_id = thread_pool->pool_size;
  pthread_mutex_unlock(&thread_pool->mutex);

  arg = pool_thread_arg_create(thread_pool, pool_thread_id, is_core);
  if (pthread_create(&thread, NULL, pool_thread_main, (void *)arg) != 0) {
    free(arg);
    pthread_mutex_lock(&thread_pool->mutex);
    thread_pool->pool_size--;
    pthread_mutex_unlock(&thread_pool->mutex);
    return false;
  }
  pthread_detach(thread);
  return true;
}


bool thread_pool_execute(thread_pool_t *thread_pool, task_t *task) {
  int pool_size;
  int core_pool_size;

  pthread_mutex_lock(&thread_pool->mutex);
  if (thread_pool->shutdown) {
    pthread_mutex_unlock(&thread_pool->mutex);
    return false;
  }
  pool_size = thread_pool->pool_size;
  core_pool_size = thread_pool->core_pool_size;
  pthread_mutex_unlock(&thread_pool->mutex);

  if (pool_size < core_pool_size) {
    if (!pool_thread_create(thread_pool, NULL, NULL, true))
      return false;
    blocking_queue_put(thread_pool->blocking_queue, (void *)task);
    return true;
  }

  if (blocking_queue_add(thread_pool->blocking_queue, (void *)task))
    return true;

  if (!pool_thread_create(thread_pool, NULL, NULL, false))
    return false;

  blocking_queue_put(thread_pool->blocking_queue, (void *)task);
  return true;
};

void thread_pool_shutdown(thread_pool_t *thread_pool) {
  int previous_pool_size;

  pthread_mutex_lock(&thread_pool->mutex);
  thread_pool->shutdown = 1;
  if (thread_pool->pool_size == 0)
    mtxprintf(pt_debug, "alive threads %d, idle threads %d\n",
              thread_pool->pool_size, thread_pool->idle_threads);
  pthread_mutex_unlock(&thread_pool->mutex);
  interrupt_delays();

  while (true) {
    pthread_mutex_lock(&thread_pool->mutex);
    if (thread_pool->pool_size == 0) {
      pthread_mutex_unlock(&thread_pool->mutex);
      break;
    }
    previous_pool_size = thread_pool->pool_size;
    pthread_mutex_unlock(&thread_pool->mutex);

    blocking_queue_put(thread_pool->blocking_queue, (void *)shutdown_task);

    pthread_mutex_lock(&thread_pool->mutex);
    while (thread_pool->pool_size == previous_pool_size)
      pthread_cond_wait(&thread_pool->termination_cond, &thread_pool->mutex);

    mtxprintf(pt_debug, "alive threads %d, idle threads %d\n",
              thread_pool->pool_size, thread_pool->idle_threads);
    pthread_mutex_unlock(&thread_pool->mutex);
  }
}
