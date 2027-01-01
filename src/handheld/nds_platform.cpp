// Copyright 2026 Z Emu contributors
// Licensed under GPLv3 or any later version
// Refer to the LICENSE.txt file included.

#include <algorithm>
#include <array>
#include <chrono>
#include <condition_variable>
#include <cstdarg>
#include <cstdio>
#include <mutex>
#include <thread>
#ifdef __ANDROID__
#include <dlfcn.h>
#endif
#include <Platform.h>
#include "handheld/nds_platform.h"

namespace {

std::mutex log_mutex;
Handheld::LogCallback log_callback;

Handheld::NdsHost* GetHost(void* userdata) {
    return static_cast<Handheld::NdsHost*>(userdata);
}

} // namespace

namespace Handheld {

void SetNdsLog(LogCallback callback) {
    std::scoped_lock lock{log_mutex};
    log_callback = std::move(callback);
}

} // namespace Handheld

// The functions that melonDS leaves to the program. The ones for files are never used, because the
// games, the saves and the BIOS are given from memory, and because there is no DSi, no SD card and
// no cheats.
namespace melonDS::Platform {

void SignalStop(StopReason, void*) {}

std::string GetLocalFilePath(const std::string& filename) {
    return filename;
}

FileHandle* OpenFile(const std::string&, FileMode) {
    return nullptr;
}

FileHandle* OpenLocalFile(const std::string&, FileMode) {
    return nullptr;
}

bool FileExists(const std::string&) {
    return false;
}

bool LocalFileExists(const std::string&) {
    return false;
}

bool CheckFileWritable(const std::string&) {
    return false;
}

bool CheckLocalFileWritable(const std::string&) {
    return false;
}

bool CloseFile(FileHandle*) {
    return false;
}

bool IsEndOfFile(FileHandle*) {
    return true;
}

bool FileReadLine(char*, int, FileHandle*) {
    return false;
}

u64 FilePosition(FileHandle*) {
    return 0;
}

bool FileSeek(FileHandle*, s64, FileSeekOrigin) {
    return false;
}

void FileRewind(FileHandle*) {}

u64 FileRead(void*, u64, u64, FileHandle*) {
    return 0;
}

bool FileFlush(FileHandle*) {
    return false;
}

u64 FileWrite(const void*, u64, u64, FileHandle*) {
    return 0;
}

u64 FileWriteFormatted(FileHandle*, const char*, ...) {
    return 0;
}

u64 FileLength(FileHandle*) {
    return 0;
}

void Log(LogLevel level, const char* fmt, ...) {
    std::array<char, 1024> text;
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text.data(), text.size(), fmt, args);
    va_end(args);
    std::string message{text.data()};
    while (!message.empty() && message.back() == '\n') {
        message.pop_back();
    }

    std::scoped_lock lock{log_mutex};
    if (!log_callback) {
        return;
    }
    switch (level) {
    case LogLevel::Debug:
        log_callback(Handheld::LogLevel::Debug, message);
        break;
    case LogLevel::Info:
        log_callback(Handheld::LogLevel::Info, message);
        break;
    case LogLevel::Warn:
        log_callback(Handheld::LogLevel::Warning, message);
        break;
    case LogLevel::Error:
        log_callback(Handheld::LogLevel::Error, message);
        break;
    }
}

struct Thread {
    std::thread thread;
};

Thread* Thread_Create(std::function<void()> func) {
    return new Thread{std::thread{std::move(func)}};
}

void Thread_Free(Thread* thread) {
    Thread_Wait(thread);
    delete thread;
}

void Thread_Wait(Thread* thread) {
    if (thread->thread.joinable()) {
        thread->thread.join();
    }
}

struct Semaphore {
    std::mutex mutex;
    std::condition_variable condition;
    int count = 0;
};

Semaphore* Semaphore_Create() {
    return new Semaphore;
}

void Semaphore_Free(Semaphore* sema) {
    delete sema;
}

void Semaphore_Reset(Semaphore* sema) {
    std::scoped_lock lock{sema->mutex};
    sema->count = 0;
}

void Semaphore_Wait(Semaphore* sema) {
    std::unique_lock lock{sema->mutex};
    sema->condition.wait(lock, [sema] { return sema->count > 0; });
    sema->count--;
}

bool Semaphore_TryWait(Semaphore* sema, int timeout_ms) {
    std::unique_lock lock{sema->mutex};
    if (!sema->condition.wait_for(lock, std::chrono::milliseconds{timeout_ms},
                                  [sema] { return sema->count > 0; })) {
        return false;
    }
    sema->count--;
    return true;
}

void Semaphore_Post(Semaphore* sema, int count) {
    {
        std::scoped_lock lock{sema->mutex};
        sema->count += count;
    }
    sema->condition.notify_all();
}

struct Mutex {
    std::mutex mutex;
};

Mutex* Mutex_Create() {
    return new Mutex;
}

void Mutex_Free(Mutex* mutex) {
    delete mutex;
}

void Mutex_Lock(Mutex* mutex) {
    mutex->mutex.lock();
}

void Mutex_Unlock(Mutex* mutex) {
    mutex->mutex.unlock();
}

bool Mutex_TryLock(Mutex* mutex) {
    return mutex->mutex.try_lock();
}

void Sleep(u64 usecs) {
    std::this_thread::sleep_for(std::chrono::microseconds{usecs});
}

u64 GetMSCount() {
    return GetUSCount() / 1000;
}

u64 GetUSCount() {
    return static_cast<u64>(std::chrono::duration_cast<std::chrono::microseconds>(
                                std::chrono::steady_clock::now().time_since_epoch())
                                .count());
}

void WriteNDSSave(const u8*, u32, u32, u32, void* userdata) {
    GetHost(userdata)->OnSaveWritten();
}

void WriteGBASave(const u8*, u32, u32, u32, void*) {}

void WriteFirmware(const Firmware&, u32, u32, void*) {}

void WriteDateTime(int, int, int, int, int, int, void*) {}

// There is nobody to play with.
void MP_Begin(void*) {}

void MP_End(void*) {}

int MP_SendPacket(u8*, int, u64, void*) {
    return 0;
}

int MP_RecvPacket(u8*, u64*, void*) {
    return 0;
}

int MP_SendCmd(u8*, int, u64, void*) {
    return 0;
}

int MP_SendReply(u8*, int, u64, u16, void*) {
    return 0;
}

int MP_SendAck(u8*, int, u64, void*) {
    return 0;
}

int MP_RecvHostPacket(u8*, u64*, void*) {
    return 0;
}

u16 MP_RecvReplies(u8*, u64, u16, void*) {
    return 0;
}

int Net_SendPacket(u8*, int, void*) {
    return 0;
}

int Net_RecvPacket(u8*, void*) {
    return 0;
}

void Camera_Start(int, void*) {}

void Camera_Stop(int, void*) {}

void Camera_CaptureFrame(int, u32*, int, int, bool, void*) {}

void Mic_Start(void*) {}

void Mic_Stop(void*) {}

int Mic_ReadInput(s16* data, int maxlength, void* userdata) {
    const int length = std::max(maxlength, 0);
    GetHost(userdata)->ReadMicrophone(data, static_cast<std::size_t>(length));
    return length;
}

AACDecoder* AAC_Init() {
    return nullptr;
}

void AAC_DeInit(AACDecoder*) {}

bool AAC_Configure(AACDecoder*, int, int) {
    return false;
}

bool AAC_DecodeFrame(AACDecoder*, const void*, int, void*, int) {
    return false;
}

bool Addon_KeyDown(KeyType, void*) {
    return false;
}

void Addon_RumbleStart(u32, void*) {}

void Addon_RumbleStop(void*) {}

float Addon_MotionQuery(MotionQueryType, void*) {
    return 0.0f;
}

// The recompiler needs these on Android to share memory.
#ifdef __ANDROID__
DynamicLibrary* DynamicLibrary_Load(const char* lib) {
    return static_cast<DynamicLibrary*>(dlopen(lib, RTLD_NOW | RTLD_LOCAL));
}

void DynamicLibrary_Unload(DynamicLibrary* lib) {
    dlclose(lib);
}

void* DynamicLibrary_LoadFunction(DynamicLibrary* lib, const char* name) {
    return dlsym(lib, name);
}
#else
DynamicLibrary* DynamicLibrary_Load(const char*) {
    return nullptr;
}

void DynamicLibrary_Unload(DynamicLibrary*) {}

void* DynamicLibrary_LoadFunction(DynamicLibrary*, const char*) {
    return nullptr;
}
#endif

} // namespace melonDS::Platform
