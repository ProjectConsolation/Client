#pragma once

#include "zone_stream.h"

#include <atomic>
#include <memory>

namespace qos
{

// Reads and inflates a fastfile in the DLL's 128 KB steps.
class ZoneFile final : public ZoneReader
{
public:
    explicit ZoneFile(const char *path);
    ~ZoneFile() override;
    ZoneFile(const ZoneFile &) = delete;
    ZoneFile &operator=(const ZoneFile &) = delete;

    bool IsOpen() const { return m_file != nullptr; }
    // Checks the version and starts the zlib stream.
    XFileHeader ReadHeader();
    void Read(void *data, size_t size) override;
    bool IsAtEnd() override;

    int64_t GetFileSize() const { return m_fileSize; }
    // Counts the file bytes that were read, for the loading bar. May be null.
    void SetProgress(std::atomic<int64_t> *progress) { m_progress = progress; }

private:
    bool FillInput();

    struct Inflate;
    void *m_file = nullptr;
    int64_t m_fileSize = 0;
    std::unique_ptr<Inflate> m_inflate;
    std::unique_ptr<uint8_t[]> m_input;
    std::atomic<int64_t> *m_progress = nullptr;
    size_t m_dataLeft = 0;
    char m_name[64]{};
};

} // namespace qos
