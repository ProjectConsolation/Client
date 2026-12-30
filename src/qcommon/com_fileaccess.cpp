#include <universal/q_shared.h>
#include "com_fileaccess.h"

#include "qcommon.h"
#include <universal/com_files.h>
#include <universal/filestream.h>


bool __cdecl FS_OSFileExists(const char *path)
{
    struct _stat64i32 status;
    return !_stat64i32(path, &status);
}

FileStream *__cdecl FileStream_OpenRead(const char *path, fsSource_t source)
{
    switch (source)
    {
    case FS_SOURCE_DISK:
        if (FILE *file = FS_FileOpenReadBinary(path))
            return new StdFileStream(file, path);
        return nullptr;
    default:
        return nullptr;
    }
}

size_t __cdecl FS_FileRead(void *ptr, size_t len, FILE *stream)
{
    const size_t read_size = fread(ptr, 1u, len, stream);
    iassert(!ferror(stream));
    return read_size;
}

size_t __cdecl FS_FileWrite(const void *ptr, size_t len, FILE *stream)
{
    return fwrite(ptr, 1u, len, stream);
}

FILE *__cdecl FS_FileOpenReadBinary(const char *filename)
{
    FILE *file;
    file = fopen(filename, "rb");
    return file;
}

FILE *__cdecl FS_FileOpenReadText(const char *filename)
{
    FILE *file;
    file = fopen(filename, "rt");
    return file;
}

FILE *__cdecl FS_FileOpenWriteBinary(const char *filename)
{
    FILE *file;
    file = fopen(filename, "wb");
    return file;
}

FILE *__cdecl FS_FileOpenAppendText(const char *filename)
{
    FILE *file;
    file = fopen(filename, "at");
    return file;
}

FILE *__cdecl FS_FileOpenWriteText(const char *filename)
{
    FILE *file;
    file = fopen(filename, "w+t");
    return file;
}

int __cdecl FS_FileGetFileSize(FILE *file)
{
    const int startPos = ftell(file);
    fseek(file, 0, SEEK_END);
    const int fileSize = ftell(file);
    fseek(file, startPos, SEEK_SET);
    return fileSize;
}

void __cdecl FS_FileClose(FILE *stream)
{
    fclose(stream);
}
