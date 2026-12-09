#pragma once
#include <windows.h>
#include <boost/json.hpp>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <cstdio>
#include <mutex>
#include <string>
#include <stdexcept>
#include <thread>

// The owner publishes immutable persistence projections. This worker never
// accesses Rime, Lua, COM, application windows, or the ranking model.
class BihuaAssociationWriter {
 public:
  struct Status { uint64_t staged=0, durable=0; std::string error; bool ready=false; };
  ~BihuaAssociationWriter() { Stop(); }
  static std::string Checksum(const std::string& bytes) {
    uint32_t hash=2166136261u;
    for(unsigned char ch:bytes) hash=(hash^ch)*16777619u;
    char text[9]{};sprintf_s(text,"%08x",hash);return text;
  }
  // Call only after Lua has acquired the shared personal-data process lock.
  // Exact revision and payload checksum bind the worker to that validated file.
  bool Start(const std::filesystem::path& path,uint64_t revision,
             const std::string& checksum) {
    if(thread_.joinable())return false;
    path_=path;
    try {
      bool exists=false;bytes_=Read(path_,exists);
      if(exists) {
        auto envelope=boost::json::parse(bytes_).as_object();
        auto payload=std::string(envelope.at("payload").as_string());
        if(Number(envelope.at("format"))!=1 ||
           Number(envelope.at("revision"))!=revision ||
           std::string(envelope.at("checksum").as_string())!=checksum ||
           Checksum(payload)!=checksum)throw std::runtime_error("checkpoint_mismatch");
        state_=boost::json::parse(payload);
        if(!state_.is_object())throw std::runtime_error("checkpoint_not_object");
        if(Number(state_.as_object().at("version"))!=2 ||
           state_.as_object().at("policy")!="shown_choice_v1")
          throw std::runtime_error("checkpoint_requires_startup_migration");
      } else {
        if(revision||!checksum.empty())throw std::runtime_error("checkpoint_missing");
        state_=boost::json::object{{"confirmed",boost::json::object{}}};
      }
      status_={revision,revision,"",true};closing_=false;
      thread_=std::thread([this]{Run();});return true;
    } catch(const std::exception& ex) {status_.error=ex.what();return false;}
  }
  Status Inspect() {std::lock_guard<std::mutex> lock(mutex_);return status_;}
  bool Submit(std::string bytes) {
    std::lock_guard<std::mutex> lock(mutex_);
    if(!status_.ready||closing_||!status_.error.empty())return false;
    if(bytes.size()>256*1024 || status_.staged-status_.durable>=64 ||
       queued_bytes_+inflight_bytes_+bytes.size()>4*1024*1024) {
      status_.error="learning_queue_full";wake_.notify_one();return false;
    }
    try {
      auto delta=boost::json::parse(bytes).as_object();
      if(Number(delta.at("format"))!=1 || Number(delta.at("base_revision"))!=status_.staged ||
         Number(delta.at("revision"))!=status_.staged+1)throw std::runtime_error("delta_revision_mismatch");
      queue_.push_back(std::move(bytes));queued_bytes_+=queue_.back().size();
      ++status_.staged;wake_.notify_one();return true;
    } catch(const std::exception& ex) {status_.error=ex.what();wake_.notify_one();return false;}
  }
  void Stop() {
    {std::lock_guard<std::mutex> lock(mutex_);closing_=true;wake_.notify_all();}
    if(thread_.joinable())thread_.join();
    std::lock_guard<std::mutex> lock(mutex_);status_.ready=false;
  }
 private:
  static uint64_t Number(const boost::json::value& value) {
    if(value.is_uint64())return value.as_uint64();
    if(value.is_int64()&&value.as_int64()>=0)return static_cast<uint64_t>(value.as_int64());
    throw std::runtime_error("invalid_revision");
  }
  static std::string Read(const std::filesystem::path& path,bool& exists) {
    std::ifstream stream(path,std::ios::binary);
    if(!stream) {
      if(!std::filesystem::exists(path)){exists=false;return {};}
      throw std::runtime_error("checkpoint_read_failed");
    }
    exists=true;std::string bytes((std::istreambuf_iterator<char>(stream)),{});
    if(stream.bad())throw std::runtime_error("checkpoint_read_failed");return bytes;
  }
  static void Apply(boost::json::value& state,const boost::json::object& delta,uint64_t revision) {
    if(Number(delta.at("base_revision"))!=revision || Number(delta.at("revision"))!=revision+1)
      throw std::runtime_error("worker_revision_mismatch");
    auto& object=state.as_object();
    for(const auto* key:{"version","policy","capacity","sequence","segment","window"})object[key]=delta.at(key);
    const auto capacity=Number(object.at("capacity"));
    if(Number(object.at("version"))!=2 || object.at("policy")!="shown_choice_v1" ||
       !capacity||capacity>5000||!object.at("window").is_array() ||
       object.at("window").as_array().size()>capacity)
      throw std::runtime_error("invalid_projection");
    auto& confirmed=object["confirmed"];
    if(confirmed.is_array()&&confirmed.as_array().empty())confirmed=boost::json::object{};
    if(!confirmed.is_object())throw std::runtime_error("invalid_confirmed_projection");
    const auto& upsert=delta.at("upsert");
    if(upsert.is_object())for(const auto& item:upsert.as_object())confirmed.as_object()[item.key()]=item.value();
    else if(!upsert.is_array()||!upsert.as_array().empty())throw std::runtime_error("invalid_upsert");
    for(const auto& phrase:delta.at("removed").as_array())confirmed.as_object().erase(phrase.as_string());
  }
  void Replace(const std::string& next) {
    bool exists=false;auto current=Read(path_,exists);
    if(current!=bytes_)throw std::runtime_error("checkpoint_write_conflict");
    auto pending=path_;pending+=L".native-pending";
    auto backup=path_;backup+=L".previous";
    HANDLE file=CreateFileW(pending.c_str(),GENERIC_WRITE,0,nullptr,CREATE_ALWAYS,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE)throw std::runtime_error("checkpoint_pending_open_failed");
    DWORD written=0;BOOL ok=WriteFile(file,next.data(),static_cast<DWORD>(next.size()),&written,nullptr);
    if(ok&&written==next.size())ok=FlushFileBuffers(file);else ok=FALSE;
    CloseHandle(file);
    if(!ok){DeleteFileW(pending.c_str());throw std::runtime_error("checkpoint_pending_write_failed");}
    ok=exists?ReplaceFileW(path_.c_str(),pending.c_str(),backup.c_str(),REPLACEFILE_IGNORE_MERGE_ERRORS,nullptr,nullptr)
             :MoveFileExW(pending.c_str(),path_.c_str(),MOVEFILE_WRITE_THROUGH);
    if(!ok) {
      // ReplaceFile can fail after moving the old active file to the backup.
      // Establish the actual postcondition before deleting any recovery file.
      bool active_exists=false;auto active=Read(path_,active_exists);
      if(active_exists&&active==next)return;
      if(!active_exists&&exists) {
        bool backup_exists=false;auto previous=Read(backup,backup_exists);
        if(backup_exists&&previous==bytes_&&CopyFileW(backup.c_str(),path_.c_str(),TRUE))
          active=Read(path_,active_exists);
      }
      if(active_exists&&active==bytes_) {
        bool pending_exists=false;auto remainder=Read(pending,pending_exists);
        if(pending_exists&&remainder==next)DeleteFileW(pending.c_str());
        throw std::runtime_error("checkpoint_replace_failed_old_restored");
      }
      throw std::runtime_error("checkpoint_replace_ambiguous_recovery_preserved");
    }
  }
  void Run() {
    while(true) {
      std::deque<std::string> batch;uint64_t revision;
      {
        std::unique_lock<std::mutex> lock(mutex_);
        wake_.wait(lock,[this]{return closing_||!queue_.empty()||!status_.error.empty();});
        if(queue_.empty()&&(closing_||!status_.error.empty()))return;
        batch.swap(queue_);inflight_bytes_=queued_bytes_;queued_bytes_=0;revision=status_.durable;
      }
      try {
        auto candidate=state_;
        for(const auto& bytes:batch){Apply(candidate,boost::json::parse(bytes).as_object(),revision);++revision;}
        auto payload=boost::json::serialize(candidate);
        boost::json::object envelope{{"format",1},{"revision",revision},{"payload",payload},{"checksum",Checksum(payload)}};
        auto next=boost::json::serialize(envelope)+"\n";
        Replace(next);
        // Publish durable only after the atomic filesystem replacement succeeds.
        state_=std::move(candidate);bytes_=std::move(next);
        std::lock_guard<std::mutex> lock(mutex_);status_.durable=revision;inflight_bytes_=0;
      } catch(const std::exception& ex) {
        std::lock_guard<std::mutex> lock(mutex_);status_.error=ex.what();queue_.clear();queued_bytes_=inflight_bytes_=0;return;
      }
    }
  }
  std::filesystem::path path_;
  boost::json::value state_;
  std::string bytes_;
  std::mutex mutex_;
  std::condition_variable wake_;
  std::deque<std::string> queue_;
  size_t queued_bytes_=0,inflight_bytes_=0;
  bool closing_=false;
  Status status_;
  std::thread thread_;
};
