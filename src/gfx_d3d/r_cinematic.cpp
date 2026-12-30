#include "r_cinematic.h"

#include "r_gfx.h"
#include "r_rendercmds.h"
#include "r_state.h"

#include "database/zone/load_menu.h"
#include "database/zone/zone_registry.h"

#include <cstdio>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace qos
{

// ---- bink2w64.dll ----

// The parts of Bink's interface that are used here.
struct BinkFile // only the start; the rest belongs to Bink
{
    uint32_t width;
    uint32_t height;
    uint32_t frames;
    uint32_t frameNum; // the one to show, from 1
};

struct BinkPlane
{
    int32_t allocate;
    void *buffer;
    uint32_t pitch;
};

enum BinkPlaneIndex : int32_t
{
    BINK_PLANE_Y = 0,
    BINK_PLANE_CR = 1,
    BINK_PLANE_CB = 2,
    BINK_PLANE_A = 3,
    BINK_PLANE_COUNT = 4,
};

constexpr int32_t BINK_FRAME_COUNT = 2;

struct BinkFrameBuffers
{
    int32_t totalFrames;
    uint32_t lumaWidth;
    uint32_t lumaHeight;
    uint32_t chromaWidth;
    uint32_t chromaHeight;
    uint32_t frameNum; // the buffer that the last decoded picture is in
    BinkPlane frames[BINK_FRAME_COUNT][BINK_PLANE_COUNT];
};
static_assert(sizeof(BinkPlane) == 24 && sizeof(BinkFrameBuffers) == 216);

enum BinkOpenFlags : uint32_t
{
    BINK_NO_FRAME_BUFFERS = 0x00000400,
    BINK_SOUND_TRACK = 0x00004000,
    BINK_ALPHA = 0x00100000,
    BINK_IO_SIZE = 0x01000000,
    BINK_FROM_MEMORY = 0x04000000,
};

constexpr uint32_t BINK_KEY_NOT_EQUAL = 128;
constexpr uint32_t BINK_KEY_CLOSEST = 2;
constexpr uint32_t BINK_IO_BUFFER_SIZE = 5617664; // 0x104120A0; the same is left for a cinematic (0x103BAC10)
constexpr int32_t BINK_FULL_VOLUME = 0x8000;
constexpr uint32_t BINK_SPEAKER_COUNT = 8;
constexpr uint32_t CINEMATIC_TRACK_COUNT = 4;

struct BinkLibrary
{
    BinkFile *(WINAPI *open)(const char *name, uint32_t flags);
    void(WINAPI *close)(BinkFile *bink);
    const char *(WINAPI *getError)();
    void(WINAPI *getFrameBuffersInfo)(BinkFile *bink, BinkFrameBuffers *buffers);
    void(WINAPI *registerFrameBuffers)(BinkFile *bink, BinkFrameBuffers *buffers);
    int32_t(WINAPI *wait)(BinkFile *bink);
    int32_t(WINAPI *doFrame)(BinkFile *bink);
    int32_t(WINAPI *shouldSkip)(BinkFile *bink);
    void(WINAPI *nextFrame)(BinkFile *bink);
    int32_t(WINAPI *pause)(BinkFile *bink, int32_t pause);
    void(WINAPI *gotoFrame)(BinkFile *bink, uint32_t frame, int32_t flags);
    uint32_t(WINAPI *getKeyFrame)(BinkFile *bink, uint32_t frame, int32_t flags);
    void(WINAPI *setSoundTrack)(uint32_t count, const uint32_t *tracks);
    int32_t(WINAPI *setSoundSystem)(void *open, uintptr_t param);
    void(WINAPI *setSpeakerVolumes)(BinkFile *bink, uint32_t track, const uint32_t *speakers, const int32_t *volumes, uint32_t count);
    void(WINAPI *setIoSize)(uint32_t size);
    void *openDirectSound;
};
static BinkLibrary s_bink;

enum class BinkState
{
    NotTried,
    Missing,
    Ready,
};
static BinkState s_binkState = BinkState::NotTried;
// Bink reads the tracks and the buffer size when it opens a file, so files are opened one at a time.
static std::mutex s_openLock;

static CinematicHost s_cinematicHost;

void R_Cinematic_SetHost(const CinematicHost &host)
{
    s_cinematicHost = host;
}

static std::string GetExeFolder()
{
    char path[MAX_PATH] = {};
    GetModuleFileNameA(nullptr, path, sizeof(path) - 1);
    std::string folder = path;
    const size_t slash = folder.find_last_of("\\/");
    folder.resize(slash == std::string::npos ? 0 : slash);
    return folder;
}

template <typename Fn>
static bool GetBinkFunction(HMODULE library, const char *name, Fn *function)
{
    *function = (Fn)(void *)GetProcAddress(library, name);
    return *function != nullptr;
}

static bool LoadBink()
{
    const std::string path = s_cinematicHost.binkLibrary ? s_cinematicHost.binkLibrary() : GetExeFolder() + "\\bink2w64.dll";
    const HMODULE library = LoadLibraryA(path.c_str());
    if (!library)
    {
        R_PrintWarning(CON_CHANNEL_GFX, "%s can't be loaded: videos stay black.\n", path.c_str());
        return false;
    }
    const bool complete = GetBinkFunction(library, "BinkOpen", &s_bink.open)
        && GetBinkFunction(library, "BinkClose", &s_bink.close)
        && GetBinkFunction(library, "BinkGetError", &s_bink.getError)
        && GetBinkFunction(library, "BinkGetFrameBuffersInfo", &s_bink.getFrameBuffersInfo)
        && GetBinkFunction(library, "BinkRegisterFrameBuffers", &s_bink.registerFrameBuffers)
        && GetBinkFunction(library, "BinkWait", &s_bink.wait)
        && GetBinkFunction(library, "BinkDoFrame", &s_bink.doFrame)
        && GetBinkFunction(library, "BinkShouldSkip", &s_bink.shouldSkip)
        && GetBinkFunction(library, "BinkNextFrame", &s_bink.nextFrame)
        && GetBinkFunction(library, "BinkPause", &s_bink.pause)
        && GetBinkFunction(library, "BinkGoto", &s_bink.gotoFrame)
        && GetBinkFunction(library, "BinkGetKeyFrame", &s_bink.getKeyFrame)
        && GetBinkFunction(library, "BinkSetSoundTrack", &s_bink.setSoundTrack)
        && GetBinkFunction(library, "BinkSetSoundSystem", &s_bink.setSoundSystem)
        && GetBinkFunction(library, "BinkSetSpeakerVolumes", &s_bink.setSpeakerVolumes)
        && GetBinkFunction(library, "BinkSetIOSize", &s_bink.setIoSize)
        && GetBinkFunction(library, "BinkOpenDirectSound", &s_bink.openDirectSound);
    if (!complete)
    {
        R_PrintWarning(CON_CHANNEL_GFX, "%s is not the Bink library this program knows: videos stay black.\n", path.c_str());
        return false;
    }
    // SUQOS: DEVIATION - the DLL plays the sound through Miles, which has no 64-bit version here.
    if (!s_bink.setSoundSystem(s_bink.openDirectSound, 0))
        R_PrintWarning(CON_CHANNEL_GFX, "Bink has no sound output: videos are silent.\n");
    return true;
}

static bool IsBinkReady()
{
    std::lock_guard lock(s_openLock);
    if (s_binkState == BinkState::NotTried)
        s_binkState = LoadBink() ? BinkState::Ready : BinkState::Missing;
    return s_binkState == BinkState::Ready;
}

// ---- a video ----

// SUQOS: DEVIATION - the DLL decodes into system memory textures and copies the changed rectangles
// (0x10412EF0, 0x10412D70). Here Bink writes to plain memory and the picture is copied whole.
class BinkVideo
{
public:
    BinkVideo() = default;
    BinkVideo(const BinkVideo &) = delete;
    BinkVideo &operator=(const BinkVideo &) = delete;
    ~BinkVideo() { Close(); }

    // file: a path, or the contents of a file, which must stay.
    bool Open(const char *file, uint32_t flags);
    void Close();
    bool IsOpen() const { return bink_ != nullptr; }
    BinkFile *Bink() const { return bink_; }

    void SetPaused(bool paused);
    // Decodes the pictures that are due. False when the video has ended.
    bool Advance(bool looping);
    // Copies the last picture when the textures do not have it yet. Needs the device.
    void Upload();
    bool HasPicture() const { return hasPicture_ && Image_HasTexture(&images_[BINK_PLANE_Y]); }
    // Null when the video has no such plane.
    const GfxImage *Image(BinkPlaneIndex plane) const { return Image_HasTexture(&images_[plane]) ? &images_[plane] : nullptr; }
    void ReleaseTextures();

private:
    void AllocateBuffers();

    BinkFile *bink_ = nullptr;
    BinkFrameBuffers buffers_{};
    std::vector<uint8_t> memory_[BINK_FRAME_COUNT][BINK_PLANE_COUNT];
    GfxImage images_[BINK_PLANE_COUNT]{};
    bool paused_ = false;
    bool hasPicture_ = false;
    bool isUploaded_ = false;
};

bool BinkVideo::Open(const char *file, uint32_t flags)
{
    Close();
    bink_ = s_bink.open(file, flags | BINK_NO_FRAME_BUFFERS | BINK_SOUND_TRACK);
    if (!bink_)
        return false;
    AllocateBuffers();
    return true;
}

void BinkVideo::AllocateBuffers()
{
    constexpr uint32_t alignment = 128;
    buffers_ = {};
    s_bink.getFrameBuffersInfo(bink_, &buffers_);
    for (int32_t frame = 0; frame < buffers_.totalFrames && frame < BINK_FRAME_COUNT; ++frame)
    {
        for (int32_t i = 0; i < BINK_PLANE_COUNT; ++i)
        {
            BinkPlane &plane = buffers_.frames[frame][i];
            if (!plane.allocate)
                continue;
            const bool isChroma = i == BINK_PLANE_CR || i == BINK_PLANE_CB;
            const uint32_t height = isChroma ? buffers_.chromaHeight : buffers_.lumaHeight;
            plane.pitch = isChroma ? buffers_.chromaWidth : buffers_.lumaWidth;
            std::vector<uint8_t> &memory = memory_[frame][i];
            memory.assign((size_t)plane.pitch * height + alignment, isChroma ? 0x80 : 0);
            plane.buffer = (void *)(((uintptr_t)memory.data() + alignment - 1) & ~(uintptr_t)(alignment - 1));
        }
    }
    s_bink.registerFrameBuffers(bink_, &buffers_);
}

void BinkVideo::Close()
{
    if (bink_)
        s_bink.close(bink_);
    bink_ = nullptr;
    ReleaseTextures();
    for (auto &frame : memory_)
        for (std::vector<uint8_t> &memory : frame)
            memory = {};
    paused_ = false;
    hasPicture_ = false;
}

void BinkVideo::ReleaseTextures()
{
    for (GfxImage &image : images_)
        Image_Release(&image);
    isUploaded_ = false;
}

void BinkVideo::SetPaused(bool paused)
{
    if (!bink_ || paused_ == paused)
        return;
    s_bink.pause(bink_, paused);
    paused_ = paused;
}

// jb_mp_s: 0x103BB570
bool BinkVideo::Advance(bool looping)
{
    if (!paused_ && !s_bink.wait(bink_))
    {
        bool decoded = !s_bink.doFrame(bink_);
        // Behind the sound: go on until it is reached. An end stays an end.
        while (s_bink.shouldSkip(bink_) && (looping || bink_->frameNum != bink_->frames))
        {
            s_bink.nextFrame(bink_);
            decoded = !s_bink.doFrame(bink_);
        }
        if (decoded)
        {
            hasPicture_ = true;
            isUploaded_ = false;
        }
        if (looping || bink_->frameNum != bink_->frames)
            s_bink.nextFrame(bink_);
        else
            return false;
    }
    return true;
}

void BinkVideo::Upload()
{
    static const char *const names[BINK_PLANE_COUNT] = { "$cinematicY", "$cinematicCr", "$cinematicCb", "$cinematicA" };
    if (!hasPicture_ || isUploaded_ || !dx.device)
        return;
    const BinkPlane *planes = buffers_.frames[buffers_.frameNum];
    for (int32_t i = 0; i < BINK_PLANE_COUNT; ++i)
    {
        const BinkPlane &plane = planes[i];
        if (!plane.buffer)
            continue;
        const bool isChroma = i == BINK_PLANE_CR || i == BINK_PLANE_CB;
        const uint32_t height = isChroma ? buffers_.chromaHeight : buffers_.lumaHeight;
        GfxImage &image = images_[i];
        if (!Image_HasTexture(&image))
        {
            image.name = names[i];
            Image_Setup(&image, (uint16_t)plane.pitch, (uint16_t)height, 1,
                IMAGE_FLAG_NOPICMIP | IMAGE_FLAG_NOMIPMAPS | IMAGE_FLAG_DYNAMIC, D3DFMT_L8);
        }
        IDirect3DTexture9 *texture = (IDirect3DTexture9 *)image.texture.basemap;
        D3DLOCKED_RECT rect;
        const HRESULT hr = texture->LockRect(0, &rect, nullptr, D3DLOCK_DISCARD);
        if (FAILED(hr)) // 0x103BC0C0
        {
            R_PrintWarning(CON_CHANNEL_GFX, "LockRect failed with error 0x%08x - %s\n", hr, R_ErrorDescription(hr));
            return;
        }
        for (uint32_t y = 0; y < height; ++y)
            memcpy((uint8_t *)rect.pBits + (ptrdiff_t)rect.Pitch * y, (const uint8_t *)plane.buffer + (size_t)plane.pitch * y,
                plane.pitch);
        texture->UnlockRect(0);
    }
    isUploaded_ = true;
}

// ---- the cinematic ----

struct CinematicRequest
{
    std::string name; // empty: stop
    uint32_t playbackFlags = 0;
    bool isChanged = false;
};

// SUQOS: DEVIATION - the DLL decodes on a thread of its own, but the render thread waits for it at the start of each
// frame (0x103BB210). So the render thread decodes here.
struct CinematicGlob // 0x10E29310
{
    std::mutex lock;
    CinematicRequest target;
    std::string nextName; // 0x10E29510
    uint32_t nextPlaybackFlags = 0;
    bool isFinished = false;   // 0x10E29619
    bool isPaused = false;     // 0x10E29744
    bool hasPicture = false;   // 0x10E29738
    // For a restart of the renderer
    std::string resumeName; // 0x11A76238
    uint32_t resumePlaybackFlags = 0;
    uint32_t resumeFrame = 0;

    // Only the thread that draws uses these.
    std::string currentName;
    uint32_t currentPlaybackFlags = 0;
    std::vector<char> file; // CINEMATIC_MEMORY_RESIDENT
    BinkVideo video;
};
static CinematicGlob s_cinematic;

static std::string GetVideoPath(const char *language, const std::string &name)
{
    return std::string(s_cinematicHost.gameFolder ? s_cinematicHost.gameFolder() : ".") + "\\zone\\" + language + "\\video\\" + name + ".bik";
}

static const char *GetVideoLanguage()
{
    return s_cinematicHost.languageFolder ? s_cinematicHost.languageFolder() : "english";
}

static void GetSoundTracks(uint32_t tracks[CINEMATIC_TRACK_COUNT])
{
    const uint32_t language = s_cinematicHost.languageIndex ? (uint32_t)s_cinematicHost.languageIndex() : 0;
    for (uint32_t i = 0; i < CINEMATIC_TRACK_COUNT; ++i)
        tracks[i] = CINEMATIC_TRACK_COUNT * language + i;
}

// jb_mp_s: 0x103BAFD0
static bool ReadCinematicFile(const std::string &path, std::vector<char> *contents, std::string *errorText)
{
    FILE *file = fopen(path.c_str(), "rb");
    if (!file)
    {
        *errorText = "Open failed";
        return false;
    }
    fseek(file, 0, SEEK_END);
    const long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size <= 0)
    {
        *errorText = size ? "GetFileSize failed (" + std::to_string(size) + ")" : "Zero file size";
        fclose(file);
        return false;
    }
    contents->resize(size);
    const size_t read = fread(contents->data(), 1, size, file);
    fclose(file);
    if (read == (size_t)size)
        return true;
    *errorText = "Read was short (wanted " + std::to_string(size) + " got " + std::to_string(read) + ")";
    return false;
}

// jb_mp_s: 0x103BB9E0
static bool OpenCinematicPath(const std::string &path, uint32_t playbackFlags, std::string *errorText)
{
    CinematicGlob &cin = s_cinematic;
    uint32_t tracks[CINEMATIC_TRACK_COUNT];
    GetSoundTracks(tracks);
    const char *source = path.c_str();
    uint32_t openFlags = BINK_ALPHA;
    if (playbackFlags & CINEMATIC_MEMORY_RESIDENT)
    {
        openFlags |= BINK_FROM_MEMORY;
        if (playbackFlags & CINEMATIC_FROM_RAWFILE)
        {
            const RawFile *rawFile = (const RawFile *)DB_FindXAssetHeader(ASSET_TYPE_RAWFILE, path.c_str(), false);
            if (!rawFile)
            {
                *errorText = "Couldn't find rawfile '" + path + "' in db";
                return false;
            }
            source = rawFile->buffer;
        }
        else
        {
            if (!ReadCinematicFile(path, &cin.file, errorText))
                return false;
            source = cin.file.data();
        }
    }
    else
    {
        openFlags |= BINK_IO_SIZE;
    }
    std::lock_guard lock(s_openLock);
    s_bink.setSoundTrack(CINEMATIC_TRACK_COUNT, tracks);
    s_bink.setIoSize(BINK_IO_BUFFER_SIZE);
    if (cin.video.Open(source, openFlags))
        return true;
    *errorText = std::string("BinkOpen: ") + s_bink.getError();
    return false;
}

// jb_mp_s: 0x103BBD40
static bool OpenCinematic(const std::string &name, uint32_t playbackFlags, std::string *errorText)
{
    if (playbackFlags & CINEMATIC_FROM_RAWFILE)
        return OpenCinematicPath("video/" + name + ".bik", playbackFlags, errorText);
    return OpenCinematicPath(GetVideoPath(GetVideoLanguage(), name), playbackFlags, errorText)
        || OpenCinematicPath(GetVideoPath("English", name), playbackFlags, errorText);
}

// The four tracks are front, centre, subwoofer and rear. jb_mp_s: 0x103BAE60
static void SetCinematicVolumes()
{
    const float scaled = (s_cinematicHost.volume ? s_cinematicHost.volume() : 1.0f) * (float)BINK_FULL_VOLUME;
    const int32_t volume = scaled >= (float)BINK_FULL_VOLUME ? BINK_FULL_VOLUME : scaled > 0.0f ? (int32_t)scaled : 0;
    const bool hasSurround = s_cinematicHost.speakerCount && s_cinematicHost.speakerCount() > 2;
    static const bool surround[CINEMATIC_TRACK_COUNT][BINK_SPEAKER_COUNT] = {
        { true, true },
        { false, false, true },
        { false, false, false, true },
        { false, false, false, false, true, true, true, true },
    };
    uint32_t tracks[CINEMATIC_TRACK_COUNT];
    GetSoundTracks(tracks);
    for (uint32_t i = 0; i < CINEMATIC_TRACK_COUNT; ++i)
    {
        int32_t volumes[BINK_SPEAKER_COUNT];
        for (uint32_t speaker = 0; speaker < BINK_SPEAKER_COUNT; ++speaker)
            volumes[speaker] = surround[hasSurround ? i : 0][speaker] ? volume : 0;
        s_bink.setSpeakerVolumes(s_cinematic.video.Bink(), tracks[i], nullptr, volumes, BINK_SPEAKER_COUNT);
    }
}

static void CloseCinematic()
{
    s_cinematic.video.Close();
    s_cinematic.file = {};
    s_cinematic.currentName.clear();
}

// jb_mp_s: 0x103BBE70
static bool OpenCinematicOrDefault(const CinematicRequest &request)
{
    if (!IsBinkReady())
        return false;
    std::string errorText;
    if (!OpenCinematic(request.name, request.playbackFlags, &errorText))
    {
        R_PrintWarning(CON_CHANNEL_GFX, "R_Cinematic_BinkOpen '%s' failed: %s; trying default.\n", request.name.c_str(),
            errorText.c_str());
        errorText.clear();
        if (!OpenCinematic("default", request.playbackFlags, &errorText))
        {
            R_PrintWarning(CON_CHANNEL_GFX, "R_Cinematic_BinkOpen '%s' failed: %s; not playing movie.\n", "default",
                errorText.c_str());
            return false;
        }
    }
    SetCinematicVolumes();
    return true;
}

// Must not hold the lock while a file is opened: the main thread asks for the state in every frame.
static void StartRequestedCinematic(const CinematicRequest &request)
{
    CinematicGlob &cin = s_cinematic;
    CloseCinematic();
    const bool isOpen = !request.name.empty() && OpenCinematicOrDefault(request);
    std::lock_guard lock(cin.lock);
    cin.hasPicture = false;
    if (isOpen)
    {
        cin.currentName = request.name;
        cin.currentPlaybackFlags = request.playbackFlags;
        if (cin.resumeFrame)
            s_bink.gotoFrame(cin.video.Bink(), cin.resumeFrame, 0);
    }
    else if (!request.name.empty())
    {
        cin.isFinished = true;
    }
    cin.resumeFrame = 0;
}

// jb_mp_s: 0x103BA7B0, 0x103BA800
static void SetCodeImages()
{
    GfxCodeImage *images = gfxCmdBufSourceState.input.codeImages;
    const BinkVideo &video = s_cinematic.video;
    const bool hasPicture = video.HasPicture();
    images[TEXTURE_SRC_CODE_CINEMATIC_Y].image = hasPicture ? video.Image(BINK_PLANE_Y) : rgp.blackImage;
    images[TEXTURE_SRC_CODE_CINEMATIC_CR].image = hasPicture ? video.Image(BINK_PLANE_CR) : rgp.grayImage;
    images[TEXTURE_SRC_CODE_CINEMATIC_CB].image = hasPicture ? video.Image(BINK_PLANE_CB) : rgp.grayImage;
    const GfxImage *alpha = hasPicture ? video.Image(BINK_PLANE_A) : rgp.blackImage;
    images[TEXTURE_SRC_CODE_CINEMATIC_A].image = alpha ? alpha : rgp.whiteImage;
}

void RB_Cinematic_UpdateFrame()
{
    CinematicGlob &cin = s_cinematic;
    CinematicRequest request;
    bool isPaused;
    {
        std::lock_guard lock(cin.lock);
        request = cin.target;
        cin.target.isChanged = false;
        isPaused = cin.isPaused;
    }
    if (request.isChanged)
        StartRequestedCinematic(request);
    if (cin.video.IsOpen())
    {
        cin.video.SetPaused(isPaused);
        const bool goesOn = cin.video.Advance((cin.currentPlaybackFlags & CINEMATIC_LOOPING) != 0);
        cin.video.Upload();
        std::lock_guard lock(cin.lock);
        cin.hasPicture = cin.video.HasPicture();
        if (!goesOn)
            cin.isFinished = true;
    }
    SetCodeImages();
}

// ---- control ----

static void SetTarget(const char *name, uint32_t playbackFlags)
{
    CinematicGlob &cin = s_cinematic;
    cin.target.name = name;
    cin.target.playbackFlags = playbackFlags;
    cin.target.isChanged = true;
    cin.isFinished = false;
    cin.isPaused = false;
}

void R_Cinematic_StartPlayback(const char *name, uint32_t playbackFlags)
{
    std::lock_guard lock(s_cinematic.lock);
    s_cinematic.nextName = name;
    s_cinematic.nextPlaybackFlags = playbackFlags;
}

void R_Cinematic_StartPlaybackNow(const char *name, uint32_t playbackFlags)
{
    std::lock_guard lock(s_cinematic.lock);
    SetTarget(name, playbackFlags);
}

void R_Cinematic_StartNextPlayback()
{
    CinematicGlob &cin = s_cinematic;
    std::lock_guard lock(cin.lock);
    if (cin.nextName.empty())
        return;
    SetTarget(cin.nextName.c_str(), cin.nextPlaybackFlags);
    cin.nextName.clear();
}

void R_Cinematic_StopPlayback()
{
    std::lock_guard lock(s_cinematic.lock);
    SetTarget("", 0);
    s_cinematic.hasPicture = false;
}

void R_Cinematic_SetPaused(bool paused)
{
    std::lock_guard lock(s_cinematic.lock);
    s_cinematic.isPaused = paused;
}

bool R_Cinematic_IsNextReady()
{
    std::lock_guard lock(s_cinematic.lock);
    return !s_cinematic.nextName.empty();
}

bool R_Cinematic_IsFinished()
{
    std::lock_guard lock(s_cinematic.lock);
    return !s_cinematic.target.isChanged && s_cinematic.isFinished;
}

bool R_Cinematic_IsInProgress()
{
    std::lock_guard lock(s_cinematic.lock);
    return s_cinematic.hasPicture && (s_cinematic.target.isChanged || !s_cinematic.isFinished);
}

static std::string s_suspendedVideo;

void R_Cinematic_SuspendMenuVideo()
{
    if (!R_Cinematic_IsInProgress())
        return;
    {
        std::lock_guard lock(s_cinematic.lock);
        s_suspendedVideo = s_cinematic.target.name;
    }
    R_Cinematic_StopPlayback();
}

void R_Cinematic_ResumeMenuVideo()
{
    if (s_suspendedVideo.empty())
        return;
    if (!R_Cinematic_IsInProgress())
        R_Cinematic_StartPlayback(s_suspendedVideo.c_str(), CINEMATIC_LOOPING);
    s_suspendedVideo.clear();
}

// The colour of the picture; null for its own.
static const float *GetCinematicColor()
{
    static const float wine[4] = { 149.0f / 255.0f, 47.0f / 255.0f, 72.0f / 255.0f, 1.0f };
    if (!s_cinematicHost.tintsMenuVideo || !s_cinematicHost.tintsMenuVideo())
        return nullptr;
    std::lock_guard lock(s_cinematic.lock);
    return s_cinematic.target.name == "bink_bkg_loop_1" ? wine : nullptr;
}

void R_Cinematic_DrawFullScreen()
{
    constexpr float movieAspect = 1.777777791023254f;
    static const float black[4] = { 0.0f, 0.0f, 0.0f, 1.0f };
    const float width = (float)vidConfig.displayWidth;
    const float height = (float)vidConfig.displayHeight;
    float halfMovie = height * 0.5f;
    if (vidConfig.aspectRatioWindow < movieAspect)
    {
        halfMovie *= vidConfig.aspectRatioWindow / movieAspect;
        const float bar = height * 0.5f - halfMovie;
        R_AddCmdDrawStretchPic(0.0f, 0.0f, width, bar, 0.0f, 0.0f, 1.0f, 1.0f, black, rgp.whiteMaterial);
        R_AddCmdDrawStretchPic(0.0f, height - bar, width, bar, 0.0f, 0.0f, 1.0f, 1.0f, black, rgp.whiteMaterial);
    }
    R_AddCmdDrawStretchPic(0.0f, height * 0.5f - halfMovie, width, 2.0f * halfMovie, 0.0f, 0.0f, 1.0f, 1.0f, GetCinematicColor(),
        rgp.cinematicMaterial);
}

bool R_Cinematic_DrawInGame(float scaleX, float scaleY, float left)
{
    const bool started = R_Cinematic_IsNextReady();
    if (started)
        R_Cinematic_StartNextPlayback();
    if (R_Cinematic_IsFinished())
        R_Cinematic_StopPlayback();
    bool isWanted;
    {
        std::lock_guard lock(s_cinematic.lock);
        isWanted = !s_cinematic.target.name.empty();
    }
    if (!started && !isWanted && !R_Cinematic_IsInProgress())
        return false;
    R_AddCmdDrawStretchPic(-107.0f * scaleX + left, 0.0f, 854.0f * scaleX, 480.0f * scaleY, 0.0f, 0.0f, 1.0f, 1.0f, GetCinematicColor(),
        rgp.cinematicMaterial);
    return true;
}

void R_Cinematic_Shutdown()
{
    CinematicGlob &cin = s_cinematic;
    if (cin.video.IsOpen())
    {
        cin.resumeName = cin.currentName;
        cin.resumePlaybackFlags = cin.currentPlaybackFlags;
        cin.resumeFrame = s_bink.getKeyFrame(cin.video.Bink(), cin.video.Bink()->frameNum, BINK_KEY_NOT_EQUAL | BINK_KEY_CLOSEST);
    }
    CloseCinematic();
    std::lock_guard lock(cin.lock);
    SetTarget("", 0);
    cin.target.isChanged = false;
    cin.hasPicture = false;
}

void R_Cinematic_Init()
{
    CinematicGlob &cin = s_cinematic;
    std::lock_guard lock(cin.lock);
    if (cin.resumeName.empty())
        return;
    SetTarget(cin.resumeName.c_str(), cin.resumePlaybackFlags);
    cin.resumeName.clear();
}

// ---- videos inside movies ----

struct MovieVideo // 280 bytes at 0x11A760A0
{
    std::string name;
    BinkVideo video;
    bool isLooping = true;
    bool isPaused = false;
    bool restarts = false;
};
static std::mutex s_movieVideosLock;
static std::vector<std::unique_ptr<MovieVideo>> s_movieVideos;

bool R_MovieVideo_Open(const char *name)
{
    if (R_MovieVideo_Find(name) != MOVIE_VIDEO_NONE)
        return true;
    if (!IsBinkReady())
        return false;
    std::unique_ptr<MovieVideo> movie = std::make_unique<MovieVideo>();
    movie->name = name;
    {
        static const uint32_t tracks[CINEMATIC_TRACK_COUNT] = { 0, 1, 2, 3 };
        std::lock_guard lock(s_openLock);
        s_bink.setSoundTrack(CINEMATIC_TRACK_COUNT, tracks);
        s_bink.setIoSize(BINK_IO_BUFFER_SIZE);
        // Unlike a cinematic only from the language's own folder.
        if (!movie->video.Open(GetVideoPath(GetVideoLanguage(), name).c_str(), BINK_IO_SIZE))
            return false;
    }
    std::lock_guard lock(s_movieVideosLock);
    s_movieVideos.push_back(std::move(movie));
    return true;
}

void R_MovieVideo_CloseAll()
{
    std::lock_guard lock(s_movieVideosLock);
    s_movieVideos.clear();
}

static int32_t FindMovieVideo(const char *name)
{
    for (size_t i = 0; i < s_movieVideos.size(); ++i)
        if (!_stricmp(s_movieVideos[i]->name.c_str(), name))
            return (int32_t)i;
    return MOVIE_VIDEO_NONE;
}

int32_t R_MovieVideo_Find(const char *name)
{
    std::lock_guard lock(s_movieVideosLock);
    return FindMovieVideo(name);
}

template <typename Change>
static bool ChangeMovieVideo(const char *name, Change change)
{
    std::lock_guard lock(s_movieVideosLock);
    const int32_t index = FindMovieVideo(name);
    if (index == MOVIE_VIDEO_NONE)
        return false;
    change(*s_movieVideos[index]);
    return true;
}

bool R_MovieVideo_Pause(const char *name, bool paused)
{
    return ChangeMovieVideo(name, [paused](MovieVideo &movie) { movie.isPaused = paused; });
}

bool R_MovieVideo_SetLooping(const char *name, bool looping)
{
    return ChangeMovieVideo(name, [looping](MovieVideo &movie) { movie.isLooping = looping; });
}

bool R_MovieVideo_Restart(const char *name)
{
    return ChangeMovieVideo(name, [](MovieVideo &movie) { movie.restarts = true; });
}

// SUQOS: DEVIATION - the DLL decodes when the movie runs and draws the picture into a texture that the movie uses.
// Here the picture is decoded when it is drawn, and the movie's shader mixes the planes.
bool RB_MovieVideo_GetPlanes(int32_t video, IDirect3DTexture9 *planes[4])
{
    std::lock_guard lock(s_movieVideosLock);
    if (video < 0 || (size_t)video >= s_movieVideos.size())
        return false;
    MovieVideo &movie = *s_movieVideos[video];
    if (movie.restarts)
        s_bink.gotoFrame(movie.video.Bink(), 1, 0);
    movie.restarts = false;
    movie.video.SetPaused(movie.isPaused);
    movie.video.Advance(movie.isLooping);
    movie.video.Upload();
    if (!movie.video.HasPicture())
        return false;
    for (int32_t i = 0; i < BINK_PLANE_COUNT; ++i)
    {
        const GfxImage *image = movie.video.Image((BinkPlaneIndex)i);
        planes[i] = image ? (IDirect3DTexture9 *)image->texture.basemap : nullptr;
    }
    return true;
}

// ---- lost device ----

void R_Cinematic_ReleaseDeviceObjects()
{
    s_cinematic.video.ReleaseTextures();
    std::lock_guard lock(s_movieVideosLock);
    for (const std::unique_ptr<MovieVideo> &movie : s_movieVideos)
        movie->video.ReleaseTextures();
}

void R_Cinematic_CreateDeviceObjects()
{
    s_cinematic.video.Upload();
    std::lock_guard lock(s_movieVideosLock);
    for (const std::unique_ptr<MovieVideo> &movie : s_movieVideos)
        movie->video.Upload();
}

} // namespace qos
