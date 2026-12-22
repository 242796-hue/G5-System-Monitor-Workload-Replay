#ifndef THREAD_QUEUE_H
#define THREAD_QUEUE_H

#include <queue>
#include <pthread.h>
#include <semaphore.h>

template <typename T>
class ThreadQueue {
public:
    explicit ThreadQueue(unsigned int max_capacity = 64) : closed_(false) {
        pthread_mutex_init(&mutex_, nullptr);
        sem_init(&sem_filled_, 0, 0);
        sem_init(&sem_free_, 0, max_capacity);
    }

    ~ThreadQueue() {
        close();
        pthread_mutex_destroy(&mutex_);
        sem_destroy(&sem_filled_);
        sem_destroy(&sem_free_);
    }

    bool push(const T& item) {
        sem_wait(&sem_free_);
        pthread_mutex_lock(&mutex_);
        if (closed_) {
            pthread_mutex_unlock(&mutex_);
            sem_post(&sem_free_);
            return false;
        }
        queue_.push(item);
        pthread_mutex_unlock(&mutex_);
        sem_post(&sem_filled_);
        return true;
    }

    bool pop(T& out) {
        sem_wait(&sem_filled_);
        pthread_mutex_lock(&mutex_);
        if (closed_ && queue_.empty()) {
            pthread_mutex_unlock(&mutex_);
            return false;
        }
        out = queue_.front();
        queue_.pop();
        pthread_mutex_unlock(&mutex_);
        sem_post(&sem_free_);
        return true;
    }

    void close() {
        pthread_mutex_lock(&mutex_);
        closed_ = true;
        pthread_mutex_unlock(&mutex_);
        // Wake waiting producers/consumers
        for (int i = 0; i < 8; ++i) {
            sem_post(&sem_filled_);
            sem_post(&sem_free_);
        }
    }

    bool isClosed() {
        pthread_mutex_lock(&mutex_);
        bool c = closed_;
        pthread_mutex_unlock(&mutex_);
        return c;
    }

private:
    std::queue<T> queue_;
    pthread_mutex_t mutex_;
    sem_t sem_filled_;
    sem_t sem_free_;
    bool closed_;
};


#endif // THREAD_QUEUE_H
