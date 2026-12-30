#include "filestream.h"


#include <qcommon/com_fileaccess.h>
#include <qcommon/qcommon.h>
#include <universal/q_shared.h>

#include <algorithm>
#include <cstdlib>
#include <cstring>

StdFileStream::StdFileStream(FILE *file, const char *name)
    : file_(file), size_(file ? FS_FileGetFileSize(file) : 0)
{
    I_strncpyz(name_, name, sizeof(name_));
}

bool StdFileStream::IsEof() const
{
    return ftell(file_) >= size_ || feof(file_);
}

int32_t StdFileStream::Tell() const
{
    return ftell(file_);
}

bool StdFileStream::Seek(int32_t offset, int32_t origin)
{
    return !fseek(file_, offset, origin);
}

int32_t StdFileStream::Read(void *buffer, int32_t size)
{
    const int32_t bytesLeft = size_ - (int32_t)ftell(file_);
    return bytesLeft > 0 ? (int32_t)fread(buffer, 1, (std::min)(size, bytesLeft), file_) : 0;
}

int32_t StdFileStream::Write(const void *buffer, int32_t size)
{
    return (int32_t)fwrite(buffer, 1, size, file_);
}

void StdFileStream::Flush()
{
    fflush(file_);
}

void StdFileStream::Close()
{
    if (!file_)
        return;
    FS_FileClose(file_);
    file_ = nullptr;
}
