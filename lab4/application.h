#pragma once
#include "file_processor.h"
#include "thread_safe_queue.h"
#include <chrono>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <thread>

enum class State { Queued, Running, Done, Cancelled, Error };

struct TaskInfo {
    std::uint64_t id = 0;
    std::filesystem::path path;
    TaskState state = TaskState::Queued;

    std::size_t attempts    = 0;   // >>> сколько раз уже пытались
    std::size_t maxAttempts = 3;   // >>> лимит попыток (настраивается)
    bool        locked      = false; // >>> «файл заблокирован»
    std::string reason;              // причина отказа (для статуса)
};
struct Job {
    std::uint64_t id = 0, size = 0;
    std::filesystem::path input, output;
    std::atomic<bool> cancel{false};
    std::atomic<std::uint64_t> bytes{0};
    State state = State::Queued;
    ProcessingStats stats;
    std::string error;
};
class Application {
    using Task = std::shared_ptr<Job>;
    ThreadSafeQueue<Task> queue_;
    mutable std::mutex mutex_;
    std::condition_variable wake_;
    std::map<std::uint64_t, Task> jobs_;
    std::filesystem::path directory_, results_;
    std::uint64_t generation_ = 0, nextId_ = 1;
    std::atomic<bool> stopping_{false};
    unsigned concurrency_;
    bool asynchronous_;
    std::string watcherError_;
    std::thread watcher_, scheduler_;
    std::vector<std::thread> workers_;
    void watch();
    void run(const Task& job);
    void schedule();
    void block(std::uint64_t id);       // заблокировать файл
    void unblock(std::uint64_t id);     // разрешить работу
    void setMaxAttempts(std::size_t n); // (опционально) менять лимит на лету
public:
    Application(const std::filesystem::path& directory, bool asynchronous);
    ~Application();
    void changeDirectory(const std::filesystem::path& directory);
    std::filesystem::path directory() const;
    void printQueue() const;
    void printStatus() const;
    void printResult(std::uint64_t id) const;
    void cancel(std::uint64_t id);
    void resetQueue();
    void resetResults();
    unsigned concurrency() const { return concurrency_; }
private:
    // >>> ваши существующие поля (queue_, results_, mtx_, cv_, threads_ и т.д.)

    std::unordered_map<std::uint64_t, TaskInfo> files_; // если ещё нет — заведите
    std::size_t defaultMaxAttempts_ = 3;

    // >>> вспомогательные:
    TaskInfo* findTaskLocked(std::uint64_t id); // поиск без повторной блокировки
    void      requeueLocked(std::uint64_t id);  // вернуть задачу в очередь
    void      workerLoop(); 
};
