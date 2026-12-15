#pragma once
#include "App.hpp"
#include <optional>

namespace sc::recreate {
// A backend MUST provide the result of the creation task, not a nearby entity.
// Sole owner of game resources until close(). No persistence of tickets or refs.
struct Request {
    std::uint64_t token;
    std::string id;
    Word model;
    OutfitKey key;
};
enum class Stage { Pending, Completed, Failed };
struct Receipt {
    std::uint64_t token{};
    Word task{};
    Stage stage = Stage::Pending;
    Ref created{}, inspected{};
    Word model{};
    OutfitKey key{};
};
enum class Cleanup { Pending, Complete, Failed };
struct Provider {
    virtual ~Provider() = default;
    // Empty = definitive refusal with no task submitted. No blind retries.
    virtual std::optional<Word> submit(const Request&) = 0;
    virtual Receipt poll(Word task) = 0;
    // Must handle late results and only release entities proven to belong to this task.
    // close only queues cleanup: called even during loading or on shutdown.
    // Complete certifies that no result can still appear. Recheck only on a safe tick.
    virtual Cleanup close(Word task, std::uint64_t token) = 0;
    virtual Cleanup checkCleanup(Word task, std::uint64_t token) = 0;
};
enum class Progress { Idle, Pending, Ready, Failed };
class Service {
    Provider* backend_;
    Word retiringTask_ = 0;
    std::uint64_t retiringToken_ = 0;
    bool faulted_ = false;
    void finishCleanup(Cleanup result) {
        if (result == Cleanup::Pending) return;
        faulted_ = result == Cleanup::Failed;
        retiringTask_ = retiringToken_ = 0;
    }
    std::optional<Request> request_;
    Word task_{};
    Ref bound_{};
    AppMs since_{};
    std::uint64_t sequence_{};
    bool attached_ = false;
    bool same(const Contact& c) const {
        return request_ && c.id == request_->id && c.model == request_->model && c.meet.outfitKey == request_->key;
    }
public:
    // The stock VISE::_CREATE_PED has no task receipt. It cannot be used here.
    explicit Service(Provider* backend = nullptr) : backend_(backend) {}
    Service(const Service&) = delete;
    Service& operator=(const Service&) = delete;
    bool available() const { return backend_ && !faulted_ && !retiringTask_; }
    bool draining() const { return retiringTask_ != 0; }
    bool faulted() const { return faulted_; }
    void drain(bool ready) {
        if (ready && draining()) finishCleanup(backend_->checkCleanup(retiringTask_,retiringToken_));
    }
    bool busy() const { return request_.has_value(); }
    bool attached() const { return attached_; }
    std::string contact() const { return request_ ? request_->id : std::string{}; }
    bool eligible(const Contact& c) const {
        return available() && !busy() && validId(c.id) && c.persisted && c.ref == Ref{} &&
               c.model && c.meet.outfitKey.valid();
    }
    bool begin(const Contact& c, AppMs now, bool ready = true) {
        if (!eligible(c) || sequence_ == UINT64_MAX) return false;
        Request req{++sequence_, c.id, c.model, c.meet.outfitKey};
        if (ready) {
            const auto task = backend_->submit(req);
            if (!task || !*task) return false;
            task_ = *task;
        }
        request_ = std::move(req);
        since_ = now;
        return true;
    }
    void close(App& app) {
        if (!busy()) return;
        if (attached_) {
            for (unsigned i=0; i<app.count(); ++i) {
                if (app.at(i).id != request_->id || !(app.at(i).ref == bound_)) continue;
                auto& c = app.edit(i);
                c.ref = {};
                c.persisted = true;
                c.recreated = false;
            }
        }
        if (task_) {
            retiringTask_ = task_;
            retiringToken_ = request_->token;
            finishCleanup(backend_->close(retiringTask_,retiringToken_));
        }
        task_ = 0;
        request_.reset();
        attached_ = false;
        bound_ = {};
    }
    Progress tick(App& app, AppMs now, bool worldReady) {
        if (!request_ || attached_) return Progress::Idle;
        auto fail = [&]() { close(app); return Progress::Failed; };
        if (app.readOnly || now < since_ || now - since_ >= 15000) return fail();
        unsigned i=0;
        while (i<app.count() && !same(app.at(i))) ++i;
        if (i==app.count() || !app.at(i).persisted || !(app.at(i).ref == Ref{})) return fail();
        if (!worldReady) return Progress::Pending;
        if (!task_) {
            const auto task = backend_->submit(*request_);
            if (!task || !*task) return fail();
            task_ = *task;
            return Progress::Pending;
        }
        const auto r = backend_->poll(task_);
        if (r.token != request_->token || r.task != task_ || r.stage == Stage::Pending) return Progress::Pending;
        if (r.stage != Stage::Completed || r.created == Ref{} || !(r.created == r.inspected) ||
            r.model != request_->model || r.key != request_->key) return fail();
        for (unsigned j=0; j<app.count(); ++j)
            if (app.at(j).ref == r.created) return fail();
        auto& c = app.edit(i);
        c.ref = bound_ = r.created;
        c.persisted = false;
        c.recreated = true;
        attached_ = true;
        return Progress::Ready;
    }
};
}
