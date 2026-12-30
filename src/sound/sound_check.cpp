// suqos_soundcheck: checks every sound of the stock zones without a sound device.
//   suqos_soundcheck <game folder> [-language <folder> <index>] [-noplay] [-render <alias> <folder>] [map]...
// Loads the start-up zones, then each map, through the asset registry. For every alias it looks up what the alias names,
// decodes the loaded sounds, and finds the streamed sounds in the packs and decodes their start and end. Then it plays
// every alias on voices that only count time, and checks that the channel table is empty again.

#include "snd_decode.h"
#include "snd_local.h"

#include <database/zone/zone_registry.h>

#include <algorithm>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>

namespace qos
{

// The zone loader leaves these two to its program (see zone_check.cpp).
void Zone_Error(const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    throw std::runtime_error(text);
}

void DB_SetDumpFunction(XAssetType, DumpFn)
{
}

static const char *s_gameFolder;
static const char *s_languageFolder = "english";
static int32_t s_language;
static bool s_play = true;
static const char *s_renderAlias;
static const char *s_renderFolder;

struct Totals
{
    uint32_t lists;
    uint32_t aliases;
    uint32_t loaded;
    uint32_t streamed;
    uint32_t notFoundAtBuild; // streams the zone marks as missing; the DLL does not play them
    uint32_t loose;
    uint32_t warnings;
    uint32_t failures;
    double loadedSeconds;
    double streamedSeconds;
};
static Totals s_totals;
static std::set<std::string> s_reported;
static std::set<std::string> s_checkedFiles;

static void Report(bool failure, const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    vsnprintf(text, sizeof(text), fmt, args);
    va_end(args);
    // The same alias is in several maps.
    if (!s_reported.insert(text).second)
        return;
    ++(failure ? s_totals.failures : s_totals.warnings);
    printf("%s %s\n", failure ? "FAIL" : "NOTE", text);
}

// ---------------------------------------------------------------------------------------------------------------------
// Voices without a device

struct NullVoice
{
    uint32_t frameCount = 0;
    uint32_t baseRate = 0;
    int32_t rate = 0;
    uint32_t channels = 0;
    double frame = 0.0;
    bool looping = false;
    bool playing = false;
    bool done = true;
};
static std::set<NullVoice *> s_nullVoices;
static int32_t s_time;
static int32_t s_nullTime;

static NullVoice *Null(const void *voice)
{
    return (NullVoice *)voice;
}

static void NullUpdate(int32_t msec)
{
    const int32_t elapsed = msec - s_nullTime;
    s_nullTime = msec;
    for (NullVoice *voice : s_nullVoices)
    {
        if (!voice->playing)
            continue;
        voice->frame += (double)elapsed * voice->rate / 1000.0;
        if (voice->frame < voice->frameCount)
            continue;
        if (voice->looping)
        {
            voice->frame = fmod(voice->frame, voice->frameCount);
            continue;
        }
        voice->frame = voice->frameCount;
        voice->playing = false;
        voice->done = true;
    }
}

static void StartNullVoice(NullVoice *voice, uint32_t frameCount, uint32_t rate, uint32_t channels)
{
    voice->frameCount = frameCount;
    voice->baseRate = rate;
    voice->rate = (int32_t)rate;
    voice->channels = channels;
    voice->frame = 0.0;
    voice->playing = false;
    voice->done = false;
}

static void *NullCreate()
{
    NullVoice *voice = new NullVoice;
    s_nullVoices.insert(voice);
    return voice;
}

static void *NullOpenStream(uint8_t *file, uint32_t size)
{
    Mp3Info info;
    const bool valid = Mp3_GetInfo(file, size, &info);
    free(file);
    if (!valid)
        return nullptr;
    NullVoice *voice = (NullVoice *)NullCreate();
    StartNullVoice(voice, info.sampleCount, info.rate, info.channels);
    return voice;
}

static void NullSetOutput(void *, const SndVoiceOutput *output)
{
    for (const float gain : output->speakers)
        if (!std::isfinite(gain) || gain < 0.0f || gain > 4.0f)
            Report(true, "a voice got the gain %g", gain);
    if (!std::isfinite(output->wet) || output->wet < 0.0f || output->wet > 4.0f)
        Report(true, "a voice got the reverb level %g", output->wet);
}

static SndVoiceBackend GetNullBackend()
{
    SndVoiceBackend backend{};
    backend.open = [](int32_t, bool)
    {
        s_nullTime = s_time;
        return true;
    };
    backend.close = [] {};
    backend.update = NullUpdate;
    backend.getSpeakerCount = [] { return 2; };
    backend.getCpuPercent = [] { return 0; };
    backend.setRoomType = [](int32_t) {};
    backend.createVoice = NullCreate;
    backend.openStream = NullOpenStream;
    backend.destroyVoice = [](void *voice)
    {
        s_nullVoices.erase(Null(voice));
        delete Null(voice);
    };
    backend.setSound = [](void *voice, const SndPcm *sound) { StartNullVoice(Null(voice), sound->frameCount, sound->rate, sound->channels); };
    backend.resume = [](void *voice) { Null(voice)->playing = !Null(voice)->done; };
    backend.stop = [](void *voice) { Null(voice)->playing = false; };
    backend.end = [](void *voice)
    {
        Null(voice)->playing = false;
        Null(voice)->done = true;
    };
    backend.isDone = [](const void *voice) { return Null(voice)->done; };
    backend.getChannels = [](const void *voice) { return Null(voice)->channels; };
    backend.getRate = [](const void *voice) { return Null(voice)->rate; };
    backend.setRate = [](void *voice, int32_t rate) { Null(voice)->rate = rate; };
    backend.setLooping = [](void *voice, bool looping) { Null(voice)->looping = looping; };
    backend.getMsPosition = [](const void *voice, int32_t *total, int32_t *current)
    {
        const NullVoice *null = Null(voice);
        const double rate = null->baseRate ? null->baseRate : 1.0;
        *total = (int32_t)(null->frameCount * 1000.0 / rate);
        *current = (int32_t)(null->frame * 1000.0 / rate);
    };
    backend.setMsPosition = [](void *voice, int32_t msec) { Null(voice)->frame = (double)msec * Null(voice)->baseRate / 1000.0; };
    backend.setOutput = NullSetOutput;
    backend.setEq = [](void *, const SndEqBand *) {};
    return backend;
}

// ---------------------------------------------------------------------------------------------------------------------
// The data

static bool IsSilent(const std::vector<int16_t> &samples)
{
    return std::all_of(samples.begin(), samples.end(), [](int16_t sample) { return sample > -8 && sample < 8; });
}

static void CheckLoadedSound(const char *alias, const char *name, const MssSound *sound)
{
    if (!sound)
    {
        Report(true, "alias '%s': loaded sound '%s' has no data", alias, name);
        return;
    }
    std::vector<int16_t> samples;
    if (!MssSound_Decode(*sound, &samples))
    {
        Report(true, "alias '%s': '%s' cannot be decoded (format %d, %u bytes, %d channels, %u Hz, block %u, %u samples)", alias, name,
            sound->format, sound->dataLen, sound->channels, sound->rate, sound->blockSize, sound->samples);
        return;
    }
    if (sound->format == 17)
    {
        // Each block has a sample in its header and two in each byte behind it.
        const uint32_t header = 4 * (uint32_t)sound->channels;
        const uint32_t blockSamples = (sound->blockSize - header) * 2 / (uint32_t)sound->channels + 1;
        const uint32_t blocks = (sound->dataLen + sound->blockSize - 1) / sound->blockSize;
        if (sound->samples > blocks * blockSamples || (blocks > 1 && sound->samples <= (blocks - 1) * blockSamples))
            Report(true, "alias '%s': '%s' says %u samples, but its %u blocks have %u each", alias, name, sound->samples, blocks, blockSamples);
    }
    if (IsSilent(samples))
        Report(false, "alias '%s': '%s' is silent", alias, name);
    s_totals.loadedSeconds += (double)sound->samples / sound->rate;
}

static bool LooseFileExists(const std::string &name)
{
    for (const char *extension : { "", ".wav", ".mp3" })
    {
        const std::string path = std::string(s_gameFolder) + "/main/sound/" + name + extension;
        FILE *file = nullptr;
        if (!fopen_s(&file, path.c_str(), "rb") && file)
        {
            fclose(file);
            return true;
        }
    }
    return false;
}

static void CheckStream(const char *alias, const char *name, const SoundFile &file)
{
    if (!file.exists)
    {
        ++s_totals.notFoundAtBuild;
        Report(false, "alias '%s': stream '%s' was missing when the zone was built", alias, name);
        return;
    }
    const SoundPackEntry entry = SoundFile_GetPackEntry(file, s_language);
    if (entry.pack == SOUND_PACK_NONE)
    {
        ++s_totals.loose;
        if (!LooseFileExists(name))
            Report(true, "alias '%s': stream '%s' is in no pack, and there is no such file", alias, name);
        return;
    }
    uint8_t *data = SoundPack_Read(s_gameFolder, entry);
    if (!data)
    {
        Report(true, "alias '%s': stream '%s' is not in pack %d (offset %u, %u bytes)", alias, name, entry.pack, entry.offset, entry.size);
        return;
    }
    Mp3Info info;
    if (!Mp3_GetInfo(data, entry.size, &info))
    {
        Report(true, "alias '%s': stream '%s' in pack %d is not an MP3", alias, name, entry.pack);
        free(data);
        return;
    }
    if (info.begin || info.junk || info.end != entry.size)
        Report(false, "alias '%s': stream '%s' in pack %d: frames from %u to %u of %u bytes, %u bytes between them", alias, name, entry.pack,
            info.begin, info.end, entry.size, info.junk);
    s_totals.streamedSeconds += (double)info.sampleCount / info.rate;

    const uint32_t frameSize = (info.end - info.begin) / info.frameCount;
    std::vector<int16_t> samples;
    uint32_t badFrames;
    const uint32_t startSize = std::min(entry.size - info.begin, frameSize * 12);
    if (!Mp3_Decode(data + info.begin, startSize, &samples, &badFrames))
        Report(true, "alias '%s': the start of stream '%s' does not decode", alias, name);
    // The first frames of a part can need bits of the ones before them.
    const uint32_t endSize = std::min(entry.size, frameSize * 12);
    if (!Mp3_Decode(data + entry.size - endSize, endSize, &samples, &badFrames))
        Report(true, "alias '%s': the end of stream '%s' does not decode", alias, name);
    free(data);
}

static void CheckReference(const snd_alias_t *alias, const char *what, const char *name)
{
    if (name && !Com_FindSoundAlias(name))
        Report(true, "alias '%s': %s alias '%s' does not exist", alias->aliasName, what, name);
}

static void CheckAlias(const snd_alias_t *alias)
{
    ++s_totals.aliases;
    CheckReference(alias, "secondary", alias->secondaryAliasName);
    CheckReference(alias, "chain", alias->chainAliasName);
    if (SND_GetAliasBus(alias) >= g_snd.busCount)
        Report(true, "alias '%s': bus %d of %d", alias->aliasName, SND_GetAliasBus(alias), g_snd.busCount);
    if (!alias->volumeFalloffCurve || alias->volumeFalloffCurve->knotCount < 1)
        Report(true, "alias '%s': no volume falloff curve", alias->aliasName);
    if (alias->volMin > alias->volMax || alias->pitchMin > alias->pitchMax || alias->pitchMin <= 0.0f)
        Report(false, "alias '%s': volume %g to %g, pitch %g to %g", alias->aliasName, alias->volMin, alias->volMax, alias->pitchMin,
            alias->pitchMax);
    if (SND_IsAliasSpatialized(alias) && alias->distMin > alias->distMax)
        Report(false, "alias '%s': distance %g to %g", alias->aliasName, alias->distMin, alias->distMax);

    const SoundFile *file = alias->soundFile;
    if (!file || !file->dir || !file->name)
    {
        Report(true, "alias '%s': no sound file", alias->aliasName);
        return;
    }
    if (!*file->dir && SND_NamesEqual(file->name, "null.wav"))
        return;
    char name[256];
    snprintf(name, sizeof(name), "%s/%s", file->dir, file->name);
    if (SND_GetAliasType(alias) != file->type)
        Report(true, "alias '%s': its flags say type %d, its file '%s' type %d", alias->aliasName, SND_GetAliasType(alias), name, file->type);
    const std::string key = name + std::string(":") + std::to_string(file->type) + ":"
        + std::to_string(file->type == SAT_LOADED ? 0u : file->packOffset[s_language]);
    if (!s_checkedFiles.insert(key).second)
        return;
    if (file->type == SAT_LOADED)
    {
        ++s_totals.loaded;
        CheckLoadedSound(alias->aliasName, name, file->u.loadSnd);
    }
    else if (file->type == SAT_STREAMED || file->type == SAT_PRIMED)
    {
        ++s_totals.streamed;
        CheckStream(alias->aliasName, name, *file);
    }
    else
    {
        Report(true, "alias '%s': '%s' has the type %d", alias->aliasName, name, file->type);
    }
}

// ---------------------------------------------------------------------------------------------------------------------
// Playing

static void CheckEmpty(const char *alias)
{
    for (int32_t i = 0; i < SND_MAX_CHANNELS; ++i)
        if (!SND_IsChannelFree(i))
            Report(true, "alias '%s': channel %d is still in use after everything was stopped", alias, i);
    for (int32_t i = 0; i < g_snd.busCount; ++i)
        if (g_snd.buses[i].voiceCount)
            Report(true, "alias '%s': bus '%s' has %d voices after everything was stopped", alias, SND_GetBusName(i), g_snd.buses[i].voiceCount);
}

static void Step(int32_t msec)
{
    s_time += msec;
    SND_Update();
}

static void PlayAlias(const snd_alias_t *alias)
{
    const float org[3] = { alias->distMin + (alias->distMax - alias->distMin) * 0.5f, 0.0f, 0.0f };
    const int32_t playbackId = SND_PlaySoundAlias(alias, SND_ENTITY_WORLD, org, 0, SND_SYSTEM_CGAME);
    const SoundFile *file = alias->soundFile;
    const bool isNull = !*file->dir && SND_NamesEqual(file->name, "null.wav");
    const bool canPlay = !isNull && (file->type == SAT_LOADED || (file->exists && file->pack[s_language] != SOUND_PACK_NONE));
    if (canPlay && playbackId == -1)
        Report(true, "alias '%s': did not play", alias->aliasName);
    int32_t length;
    if (playbackId > 0 && (!SND_GetKnownLength(playbackId, &length) || length <= 0))
        Report(true, "alias '%s': has no length", alias->aliasName);
    for (int32_t i = 0; i < 4; ++i)
        Step(50);
    SND_StopSounds(SND_STOP_ALL);
    CheckEmpty(alias->aliasName);
}

// What a zone change does to a sound that plays, and how a looping one goes on and ends.
static void CheckLoopAndZoneChange(const std::vector<const snd_alias_list_t *> &lists)
{
    for (const snd_alias_list_t *list : lists)
    {
        const snd_alias_t *alias = list->head;
        if (list->count != 1 || !SND_IsAliasLooping(alias) || !SND_IsAliasSpatialized(alias) || SND_GetAliasType(alias) != SAT_LOADED
            || alias->secondaryAliasName || alias->startDelay)
            continue;
        const float org[3] = { alias->distMin, 0.0f, 0.0f };
        const auto playing = [alias]
        {
            int32_t count = 0;
            for (const snd_channel_info_t &chaninfo : g_snd.chaninfo)
                count += chaninfo.alias0 == alias;
            return count;
        };
        for (int32_t i = 0; i < 3; ++i)
        {
            SND_StopOldLoopingSounds();
            SND_PlaySoundAlias(alias, SND_ENTITY_WORLD, org, 0, SND_SYSTEM_CGAME);
            Step(50);
            if (playing() != 1)
                Report(true, "looping alias '%s' plays %d times", alias->aliasName, playing());
        }
        DB_SaveSounds();
        DB_LoadSounds();
        if (playing() != 1)
            Report(true, "looping alias '%s' is lost over a zone change", alias->aliasName);
        SND_StopOldLoopingSounds();
        Step(50);
        SND_StopOldLoopingSounds();
        if (playing())
            Report(true, "looping alias '%s' does not end when it is not played again", alias->aliasName);
        SND_StopSounds(SND_STOP_ALL);
        printf("     loop and zone change checked with '%s'\n", alias->aliasName);
        return;
    }
    printf("     no alias to check looping with\n");
}

static void CheckNear(const char *what, float value, float wanted)
{
    if (fabsf(value - wanted) > 0.001f)
        Report(true, "%s is %g, wanted %g", what, value, wanted);
}

// The rules of Miles against numbers worked out by hand from mss32.dll.
static void CheckLevels()
{
    const SndMilesLevels center = SND_MilesSetLevels(0.5f, 0.5f);
    CheckNear("the pan of equal levels", center.pan, 0.5f);
    CheckNear("the volume of equal levels", center.volume, 0.61557f);
    CheckNear("the pan of the right level alone", SND_MilesSetLevels(0.0f, 0.5f).pan, 1.0f);
    float gains[SND_SPEAKER_COUNT];
    const float front[3] = { 0.0f, 0.0f, 100.0f };
    SND_MilesPan(front, 1000.0f, 2, gains);
    CheckNear("the left gain of a sound in front", gains[SND_SPEAKER_FRONT_LEFT], 0.96191f);
    CheckNear("the right gain of a sound in front", gains[SND_SPEAKER_FRONT_RIGHT], 0.96191f);
    const float right[3] = { 100.0f, 0.0f, 0.0f };
    SND_MilesPan(right, 1000.0f, 2, gains);
    CheckNear("the left gain of a sound at the right", gains[SND_SPEAKER_FRONT_LEFT], 0.22672f);
    CheckNear("the right gain of a sound at the right", gains[SND_SPEAKER_FRONT_RIGHT], 1.0f);
    SND_MilesPan(right, 50.0f, 2, gains);
    CheckNear("the gain beyond the distance", gains[SND_SPEAKER_FRONT_RIGHT], 0.0f);
}

// ---------------------------------------------------------------------------------------------------------------------
// WAV

static bool WriteWave(const std::string &path, const std::vector<int16_t> &samples, uint32_t rate, uint32_t channels)
{
    FILE *file = nullptr;
    if (fopen_s(&file, path.c_str(), "wb") || !file)
        return false;
    const uint32_t dataSize = (uint32_t)(samples.size() * sizeof(int16_t));
    const uint32_t riffSize = 36 + dataSize;
    const uint32_t formatSize = 16;
    const uint16_t format[2] = { 1, (uint16_t)channels };
    const uint32_t rates[2] = { rate, rate * channels * 2 };
    const uint16_t sizes[2] = { (uint16_t)(channels * 2), 16 };
    fwrite("RIFF", 1, 4, file);
    fwrite(&riffSize, 4, 1, file);
    fwrite("WAVEfmt ", 1, 8, file);
    fwrite(&formatSize, 4, 1, file);
    fwrite(format, 2, 2, file);
    fwrite(rates, 4, 2, file);
    fwrite(sizes, 2, 2, file);
    fwrite("data", 1, 4, file);
    fwrite(&dataSize, 4, 1, file);
    fwrite(samples.data(), 1, dataSize, file);
    fclose(file);
    return true;
}

// The sound itself, without the alias's volume and pitch. One file for each alias of the list.
static bool RenderAlias(const char *name)
{
    const snd_alias_list_t *list = Com_FindSoundAlias(name);
    if (!list)
        return false;
    for (int32_t i = 0; i < list->count; ++i)
    {
        const SoundFile *file = list->head[i].soundFile;
        std::vector<int16_t> samples;
        uint32_t rate = 0;
        uint32_t channels = 0;
        if (file && file->type == SAT_LOADED && file->u.loadSnd)
        {
            MssSound_Decode(*file->u.loadSnd, &samples);
            rate = file->u.loadSnd->rate;
            channels = (uint32_t)file->u.loadSnd->channels;
        }
        else if (file)
        {
            const SoundPackEntry entry = SoundFile_GetPackEntry(*file, s_language);
            if (uint8_t *data = SoundPack_Read(s_gameFolder, entry))
            {
                Mp3Info info;
                uint32_t badFrames;
                if (Mp3_GetInfo(data, entry.size, &info) && Mp3_Decode(data, entry.size, &samples, &badFrames))
                {
                    rate = info.rate;
                    channels = info.channels;
                }
                free(data);
            }
        }
        const std::string path = std::string(s_renderFolder) + "/" + name + "_" + std::to_string(i) + ".wav";
        if (samples.empty())
            printf("     %s: nothing to write\n", path.c_str());
        else
            printf("     %s: %s, %u Hz, %u channels, %.2f s\n", path.c_str(), WriteWave(path, samples, rate, channels) ? "written" : "NOT written",
                rate, channels, (double)samples.size() / channels / rate);
    }
    return true;
}

// ---------------------------------------------------------------------------------------------------------------------

static void CheckSounds(const char *when)
{
    const Totals before = s_totals;
    SND_SetVoiceBackend(GetNullBackend());
    if (!SND_Init())
        Zone_Error("SND_Init failed");
    const float origin[3]{};
    const float axis[3][3] = { { 1.0f, 0.0f, 0.0f }, { 0.0f, 1.0f, 0.0f }, { 0.0f, 0.0f, 1.0f } };
    SND_SetListener(0, 0, origin, axis);

    std::vector<const snd_alias_list_t *> lists;
    DB_EnumXAssets(
        ASSET_TYPE_SOUND,
        [](void *asset, void *data) { ((std::vector<const snd_alias_list_t *> *)data)->push_back((const snd_alias_list_t *)asset); }, &lists,
        false);
    for (const snd_alias_list_t *list : lists)
    {
        ++s_totals.lists;
        if (!list->head || list->count < 1)
        {
            Report(false, "alias list '%s' is empty", list->aliasName);
            continue;
        }
        for (int32_t i = 0; i < list->count; ++i)
            CheckAlias(&list->head[i]);
    }
    if (s_play)
    {
        for (const snd_alias_list_t *list : lists)
            for (int32_t i = 0; list->head && i < list->count; ++i)
                if (list->head[i].soundFile)
                    PlayAlias(&list->head[i]);
        CheckLoopAndZoneChange(lists);
    }
    printf("%s: %d buses, %u lists, %u aliases, %u new loaded sounds, %u new streams\n", when, g_snd.busCount, s_totals.lists - before.lists,
        s_totals.aliases - before.aliases, s_totals.loaded - before.loaded, s_totals.streamed - before.streamed);
    if (s_renderAlias && RenderAlias(s_renderAlias))
        s_renderAlias = nullptr;
    SND_Shutdown();
}

static int Run(const std::vector<const char *> &maps)
{
    DBHooks dbHooks;
    dbHooks.print = [](int, const char *text) { printf("  %s", text); };
    dbHooks.basePath = [] { return s_gameFolder; };
    dbHooks.languageFolder = [] { return s_languageFolder; };
    DB_SetHooks(dbHooks);

    SndHost host;
    // The warnings of the bus file and the errors of playing.
    host.printWarning = [](int32_t, const char *text) { Report(false, "%.*s", (int)strcspn(text, "\n"), text); };
    host.printError = [](int32_t, const char *text) { Report(true, "%.*s", (int)strcspn(text, "\n"), text); };
    host.error = [](const char *text) { throw std::runtime_error(text); };
    host.milliseconds = [] { return s_time; };
    host.getGameFolder = [] { return s_gameFolder; };
    host.getLanguage = [] { return s_language; };
    SND_SetHost(host);
    s_time = 1000;

    try
    {
        CheckLevels();
        const XZoneInfo configuration[] = { { "configuration_mp", 0, 0 } };
        DB_LoadXAssets(configuration, 1, false);
        DB_SyncXAssets();
        const XZoneInfo code[] = { { "code_post_gfx_mp", 0, 0 } };
        DB_LoadXAssets(code, 1, true);
        DB_SyncXAssets();
        const XZoneInfo common[] = { { "common_mp", 17, 0 }, { "ui_mp", 34, 0 } };
        DB_LoadXAssets(common, 2, true);
        DB_SyncXAssets();
        CheckSounds("start-up");
        for (const char *map : maps)
        {
            const XZoneInfo level[] = { { map, 2, 2 } };
            DB_LoadXAssets(level, 1, false);
            DB_SyncXAssets();
            CheckSounds(map);
        }
    }
    catch (const std::exception &error)
    {
        printf("FAIL %s\n", error.what());
        ++s_totals.failures;
    }
    DB_ShutdownXAssets();
    if (s_renderAlias)
        printf("no alias '%s' in the loaded zones\n", s_renderAlias);
    printf("%u loaded sounds (%.0f s), %u streams (%.0f s, %u loose, %u missing at build time), %u notes, %u failures\n", s_totals.loaded,
        s_totals.loadedSeconds, s_totals.streamed, s_totals.streamedSeconds, s_totals.loose, s_totals.notFoundAtBuild, s_totals.warnings,
        s_totals.failures);
    return s_totals.failures ? 1 : 0;
}

} // namespace qos

int main(int argc, char **argv)
{
    using namespace qos;
    std::vector<const char *> maps;
    for (int i = 1; i < argc; ++i)
    {
        if (!strcmp(argv[i], "-language") && i + 2 < argc)
        {
            s_languageFolder = argv[++i];
            s_language = atoi(argv[++i]);
        }
        else if (!strcmp(argv[i], "-noplay"))
        {
            s_play = false;
        }
        else if (!strcmp(argv[i], "-render") && i + 2 < argc)
        {
            s_renderAlias = argv[++i];
            s_renderFolder = argv[++i];
        }
        else if (!s_gameFolder)
        {
            s_gameFolder = argv[i];
        }
        else
        {
            maps.push_back(argv[i]);
        }
    }
    if (!s_gameFolder || s_language < 0 || s_language >= SOUND_LANGUAGE_COUNT)
    {
        printf("usage: suqos_soundcheck <game folder> [-language <folder> <index>] [-noplay] [-render <alias> <folder>] [map]...\n");
        return 2;
    }
    return Run(maps);
}
