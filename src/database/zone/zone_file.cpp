#include "zone_file.h"

#include <zlib/zlib.h>

#include <cstdio>

namespace qos
{

static constexpr size_t FILE_STEP = 0x20000;

struct ZoneFile::Inflate
{
    z_stream stream{};
    bool started = false;
    bool ended = false;
};

ZoneFile::ZoneFile(const char *path)
    : m_inflate(std::make_unique<Inflate>()), m_input(std::make_unique<uint8_t[]>(FILE_STEP))
{
    const char *name = path;
    for (const char *c = path; *c; ++c)
        if (*c == '\\' || *c == '/')
            name = c + 1;
    snprintf(m_name, sizeof(m_name), "%s", name);
    FILE *file = nullptr;
    if (fopen_s(&file, path, "rb") || !file)
        return;
    m_file = file;
    _fseeki64(file, 0, SEEK_END);
    m_fileSize = _ftelli64(file);
    _fseeki64(file, 0, SEEK_SET);
}

ZoneFile::~ZoneFile()
{
    if (m_inflate->started)
        inflateEnd(&m_inflate->stream);
    if (m_file)
        fclose((FILE *)m_file);
}

bool ZoneFile::FillInput()
{
    const size_t size = fread(m_input.get(), 1, FILE_STEP, (FILE *)m_file);
    if (ferror((FILE *)m_file))
        Zone_Error("Read error of file '%s'", m_name);
    m_inflate->stream.next_in = m_input.get();
    m_inflate->stream.avail_in = (uInt)size;
    if (m_progress)
        *m_progress += (int64_t)size;
    return size != 0;
}

// jb_mp_s: 0x103DDFF0
XFileHeader ZoneFile::ReadHeader()
{
    XFileHeader header;
    if (!FillInput() || m_inflate->stream.avail_in < sizeof(header))
        Zone_Error("Zone '%s' has empty file", m_name);
    memcpy(&header, m_input.get(), sizeof(header));
    if (header.version != XFILE_VERSION)
        Zone_Error(header.version > XFILE_VERSION
                ? "Zone '%s' is newer than client executable (version %d, expecting %d)"
                : "Zone '%s' is out of date (version %d, expecting %d)",
            m_name, header.version, XFILE_VERSION);
    m_inflate->stream.next_in += sizeof(header);
    m_inflate->stream.avail_in -= (uInt)sizeof(header);
    if (inflateInit(&m_inflate->stream) != Z_OK)
        Zone_Error("Zone '%s': cannot start inflate", m_name);
    m_inflate->started = true;
    m_dataLeft = header.size;
    return header;
}

void ZoneFile::Read(void *data, size_t size)
{
    if (size > m_dataLeft)
        Zone_Error("Zone '%s': read %zu bytes past the end", m_name, size - m_dataLeft);
    m_dataLeft -= size;
    z_stream &stream = m_inflate->stream;
    stream.next_out = (Bytef *)data;
    stream.avail_out = (uInt)size;
    while (stream.avail_out)
    {
        if (m_inflate->ended || (!stream.avail_in && !FillInput()))
            Zone_Error("Zone '%s' ends %u bytes early", m_name, stream.avail_out);
        const int result = inflate(&stream, Z_SYNC_FLUSH);
        if (result == Z_STREAM_END)
            m_inflate->ended = true;
        else if (result != Z_OK && result != Z_BUF_ERROR)
            Zone_Error("Zone '%s' has bad data (inflate %d)", m_name, result);
    }
}

bool ZoneFile::IsAtEnd()
{
    return !m_dataLeft;
}

} // namespace qos
