#pragma once

#include <zlib/zlib.h>

#include <cstdint>
#include <cstdio>

#define FILESTREAM_CHUNK_SIZE 0x8000

class FileStream
{
public:
    virtual ~FileStream() = default;
    virtual bool IsValid() const = 0;
    virtual bool IsEof() const = 0;
    virtual bool IsClosed() const = 0;
    virtual int32_t GetSize() const = 0;
    virtual int32_t Tell() const = 0;
    virtual bool Seek(int32_t offset, int32_t origin) = 0;
    virtual int32_t Read(void *buffer, int32_t size) = 0;
    virtual int32_t Write(const void *buffer, int32_t size) = 0;
    virtual void Flush() = 0;
    virtual void Close() = 0;
    virtual int32_t GetStatus() const { return 0; }
};

class StdFileStream : public FileStream
{
public:
    StdFileStream(FILE *file, const char *name);
    ~StdFileStream() override { Close(); }
    bool IsValid() const override { return file_ != nullptr; }
    bool IsEof() const override;
    bool IsClosed() const override { return !file_; }
    int32_t GetSize() const override { return size_; }
    int32_t Tell() const override;
    bool Seek(int32_t offset, int32_t origin) override;
    int32_t Read(void *buffer, int32_t size) override;
    int32_t Write(const void *buffer, int32_t size) override;
    void Flush() override;
    void Close() override;
    int32_t GetStatus() const override { return ferror(file_); }

private:
    char name_[256];
    FILE *file_;
    int32_t size_;
};

