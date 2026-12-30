#pragma once
#include <cstdio>
#include <cstdint>

class FileStream;

enum fsSource_t : __int32
{
    FS_SOURCE_DISK = 0x0,
    FS_SOURCE_IIPS = 0x1,
};

FileStream *__cdecl FileStream_OpenRead(const char *path, fsSource_t source);
bool __cdecl FS_OSFileExists(const char *path);

size_t __cdecl FS_FileRead(void *ptr, size_t len, FILE *stream);
size_t __cdecl FS_FileWrite(const void *ptr, size_t len, FILE *stream);
FILE *__cdecl FS_FileOpenReadBinary(const char *filename);
FILE *__cdecl FS_FileOpenReadText(const char *filename);
FILE *__cdecl FS_FileOpenWriteBinary(const char *filename);
FILE *__cdecl FS_FileOpenAppendText(const char *filename);
FILE *__cdecl FS_FileOpenWriteText(const char *filename);
void __cdecl FS_FileClose(FILE *stream);
int __cdecl FS_FileGetFileSize(FILE *file);
