#include <algorithm>
#include <atomic>
#include <future>
#include "cdrom_cuebin_image.h"
#include "audio_decoder.h"
#include "media_file.h"

bool g_mcp_stdio_mode = false;
static const u32 chunk_size = 16;

struct ChunkSource
{
    std::promise<void> started;
    std::promise<void> resume;
    std::future<void> resumed = resume.get_future();
    std::atomic<bool> blocked{false};

    void Read(u64 offset, u8* buffer, u32 size)
    {
        memset(buffer, (int)(offset / chunk_size), size);
        if ((offset == 2 * chunk_size) && !blocked.exchange(true))
        {
            started.set_value();
            resumed.wait();
        }
    }
};

class TestFile : public MediaFile
{
public:
    explicit TestFile(ChunkSource& source) : m_source(source) {}
    bool Open(const char*) override { return true; }
    void Close() override {}
    bool IsOpen() const override { return true; }
    bool IsValid() const override { return true; }
    bool CanSeek() const override { return true; }
    s64 GetSize() override { return 4 * chunk_size; }
    s64 Tell() override { return m_offset; }
    bool Seek(s64 offset) override { m_offset = offset; return true; }
    s64 Read(void* buffer, u64 size) override
    {
        m_source.Read(m_offset, (u8*)buffer, (u32)size);
        m_offset += size;
        return size;
    }

private:
    ChunkSource& m_source;
    s64 m_offset = 0;
};

class TestDecoder : public AudioDecoder
{
public:
    explicit TestDecoder(ChunkSource& source) : m_source(source) {}
    bool Open(MediaFile*, const char*) override { return true; }
    void Close() override {}
    u64 GetFrameCount() const override { return chunk_size; }
    bool ReadPcm(u64 offset, u8* buffer, u32 size) override
    {
        m_source.Read(offset, buffer, size);
        return true;
    }

private:
    ChunkSource& m_source;
};

static bool CheckReadAhead(bool decoded)
{
    const char* name = decoded ? "AudioDecoder" : "MediaFile";
    ChunkSource source;
    std::future<void> started = source.started.get_future();
    CdRomCueBinImage image;
    auto options = GG_CdRomCueBinStreamingLoadOptions();
    options.chunk_size = chunk_size;
    options.max_cached_chunks = 2;
    options.read_ahead_chunks = 1;
    image.SetLoadOptions(options);

    auto* file = new CdRomCueBinImage::ImgFile;
    image.InitImgFile(file);
    image.m_img_files.push_back(file);
    file->file = new TestFile(source);
    file->file_size = file->file->GetSize();
    file->is_decoded = decoded;
    if (decoded)
    {
        file->audio_decoder = new TestDecoder(source);
        file->decoded_pcm_size = file->audio_decoder->GetFrameCount() * 4;
    }
    if (!image.SetupFileChunks(file) || !image.PreloadChunks(file, 0, 2))
        return false;
    const u8* first_slot = image.GetChunkData(file, 0);

    image.StartReadAheadWorker();
    image.QueueChunk(file, 2);
    if (started.wait_for(std::chrono::seconds(2)) != std::future_status::ready)
    {
        source.resume.set_value();
        image.StopReadAheadWorker();
        fprintf(stderr, "%s readahead did not reach the blocked load\n", name);
        return false;
    }

    auto hit = std::async(std::launch::async, [&] {
        u8 data[8];
        const u8 expected[] = { 0, 0, 0, 0, 1, 1, 1, 1 };
        return image.ReadFromImgFile(file, chunk_size - 4, data, sizeof(data)) &&
            memcmp(data, expected, sizeof(data)) == 0;
    });
    bool ready = hit.wait_for(std::chrono::seconds(1)) == std::future_status::ready;
    source.resume.set_value();
    bool hit_ok = hit.get();
    image.StopReadAheadWorker();
    if (!ready || !hit_ok)
    {
        fprintf(stderr, "%s readahead blocked or corrupted the cached read\n", name);
        return false;
    }

    u8 data[chunk_size];
    if (!image.ReadFromImgFile(file, 2 * chunk_size, data, sizeof(data)) ||
        !std::all_of(data, data + sizeof(data), [](u8 value) { return value == 2; }) ||
        !image.LoadChunk(file, 0) || image.GetChunkData(file, 0) != first_slot)
    {
        fprintf(stderr, "%s readahead failed to publish or reuse the evicted slot buffer\n", name);
        return false;
    }
    printf("%s readahead: cache hit completed during load, bytes match, buffer reused\n", name);
    return true;
}

int main()
{
    bool file_passed = CheckReadAhead(false);
    bool decoder_passed = CheckReadAhead(true);
    return file_passed && decoder_passed ? 0 : 1;
}
