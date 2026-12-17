// Linux music player for VI Emotes: plays intro + looping WAV music through
// PulseAudio (the Linux desktop's sound server). Same public interface as the
// Windows XAudio2 player so plugin.cpp stays unchanged.

class MusicPlayer {
    struct LoadReq {
        uint64_t gen = 0;
        std::wstring intro_path;
        std::wstring loop_path;
        bool should_loop = true;
    };

    std::mutex req_mtx_;
    std::condition_variable req_cv_;
    std::thread loader_thread_;
    bool loader_started_ = false;
    bool stop_loader_ = false;
    bool has_req_ = false;
    LoadReq pending_req_{};

    std::atomic<uint64_t> latest_gen_{0};
    std::atomic<bool> paused_{false};
    std::atomic<float> vol_{0.55f};
    std::atomic<bool> available_{true};

    static bool present(const WAVEFORMATEX& f)
    {
        return (f.wFormatTag == WAVE_FORMAT_PCM && f.wBitsPerSample == 16) ||
               (f.wFormatTag == WAVE_FORMAT_IEEE_FLOAT && f.wBitsPerSample == 32);
    }

    static bool to_spec(const WAVEFORMATEX& f, pa_sample_spec& ss)
    {
        if (!present(f) || f.nChannels < 1 || f.nChannels > 2 || f.nSamplesPerSec < 8000)
            return false;
        ss.channels = static_cast<uint8_t>(f.nChannels);
        ss.rate = f.nSamplesPerSec;
        if (f.wFormatTag == WAVE_FORMAT_PCM)
            ss.format = PA_SAMPLE_S16LE;
        else
            ss.format = PA_SAMPLE_FLOAT32LE;
        return true;
    }

    // Writes `pcm` to the stream with software volume. Returns false when the
    // request was cancelled (new clip, stop).
    bool feed(pa_simple* s, const pa_sample_spec& ss, const std::vector<uint8_t>& pcm, uint64_t gen)
    {
        const size_t frame_bytes = ss.channels * (ss.format == PA_SAMPLE_S16LE ? 2u : 4u);
        if (frame_bytes == 0 || pcm.empty())
            return true;
        const size_t chunk_frames = 1024;
        const size_t chunk_bytes = chunk_frames * frame_bytes;
        std::vector<uint8_t> buf(chunk_bytes);
        size_t off = 0;
        while (off < pcm.size()) {
            if (latest_gen_.load(std::memory_order_acquire) != gen)
                return false;
            if (paused_.load(std::memory_order_acquire)) {
                Sleep(10);
                continue;
            }
            if (stop_loader_)
                return false;
            const size_t n = std::min(chunk_bytes, pcm.size() - off);
            const float v = std::clamp(vol_.load(std::memory_order_relaxed), 0.0f, 2.5f);
            std::memcpy(buf.data(), pcm.data() + off, n);
            if (ss.format == PA_SAMPLE_S16LE) {
                auto* samples = reinterpret_cast<int16_t*>(buf.data());
                const size_t count = n / 2u;
                for (size_t i = 0; i < count; ++i) {
                    float x = static_cast<float>(samples[i]) * v;
                    samples[i] = static_cast<int16_t>(std::clamp(x, -32768.0f, 32767.0f));
                }
            } else {
                auto* samples = reinterpret_cast<float*>(buf.data());
                const size_t count = n / 4u;
                for (size_t i = 0; i < count; ++i)
                    samples[i] = std::clamp(samples[i] * v, -1.0f, 1.0f);
            }
            int err = 0;
            if (pa_simple_write(s, buf.data(), n, &err) < 0)
                return false;
            off += n;
        }
        return true;
    }

    void run()
    {
        for (;;) {
            LoadReq req{};
            {
                std::unique_lock<std::mutex> lk(req_mtx_);
                req_cv_.wait(lk, [this]() { return stop_loader_ || has_req_; });
                if (stop_loader_)
                    return;
                if (!has_req_)
                    continue;
                req = pending_req_;
                has_req_ = false;
            }
            if (req.gen != latest_gen_.load(std::memory_order_acquire))
                continue;
            WavData in_w{}, lp_w{};
            const bool hi = !req.intro_path.empty() && load_wav_file(req.intro_path, in_w);
            if (req.gen != latest_gen_.load(std::memory_order_acquire))
                continue;
            const bool hl = !req.loop_path.empty() && load_wav_file(req.loop_path, lp_w);
            if (req.gen != latest_gen_.load(std::memory_order_acquire))
                continue;
            if (!hi && !hl)
                continue;

            pa_sample_spec ss{};
            const WAVEFORMATEX& first = hi ? in_w.fmt : lp_w.fmt;
            if (!to_spec(first, ss)) {
                available_.store(false, std::memory_order_release);
                continue;
            }
            int err = 0;
            pa_simple* s = pa_simple_new(nullptr, "VI Emotes", PA_STREAM_PLAYBACK, nullptr, "emote music", &ss,
                                         nullptr, nullptr, &err);
            if (!s)
                continue;

            bool cancelled = false;
            if (hi) {
                cancelled = !feed(s, ss, in_w.pcm, req.gen);
                if (!cancelled && hl && (lp_w.fmt.wFormatTag != in_w.fmt.wFormatTag ||
                                         lp_w.fmt.nChannels != in_w.fmt.nChannels ||
                                         lp_w.fmt.nSamplesPerSec != in_w.fmt.nSamplesPerSec ||
                                         lp_w.fmt.wBitsPerSample != in_w.fmt.wBitsPerSample)) {
                    // Different formats between intro and loop: open a new stream for the loop.
                    pa_simple_free(s);
                    s = nullptr;
                    pa_sample_spec ls{};
                    if (to_spec(lp_w.fmt, ls)) {
                        s = pa_simple_new(nullptr, "VI Emotes", PA_STREAM_PLAYBACK, nullptr, "emote music", &ls,
                                          nullptr, nullptr, &err);
                        ss = ls;
                    }
                }
            }
            if (!cancelled && s) {
                do {
                    if (!hl)
                        break;
                    if (!feed(s, ss, lp_w.pcm, req.gen)) {
                        cancelled = true;
                        break;
                    }
                } while (req.should_loop && latest_gen_.load(std::memory_order_acquire) == req.gen &&
                         !paused_.load(std::memory_order_acquire));
            }
            if (s) {
                (void)pa_simple_drain(s, &err);
                pa_simple_free(s);
            }
        }
    }

    void ensure_loader_started()
    {
        std::unique_lock lk(req_mtx_);
        if (!loader_started_) {
            stop_loader_ = false;
            loader_started_ = true;
            loader_thread_ = std::thread([this]() { run(); });
        }
    }

public:
    bool available()
    {
        ensure_loader_started();
        return available_.load(std::memory_order_acquire);
    }

    bool play(const std::wstring& intro_path, const std::wstring& loop_path, bool should_loop, float vol,
              bool start_paused)
    {
        if (intro_path.empty() && loop_path.empty())
            return false;
        ensure_loader_started();
        const uint64_t gen = latest_gen_.fetch_add(1u, std::memory_order_acq_rel) + 1u;
        paused_.store(start_paused, std::memory_order_release);
        vol_.store(std::clamp(vol, 0.0f, 2.5f), std::memory_order_relaxed);
        {
            std::unique_lock<std::mutex> lk(req_mtx_);
            pending_req_ = {gen, intro_path, loop_path, should_loop};
            has_req_ = true;
        }
        req_cv_.notify_all();
        return true;
    }

    void stop()
    {
        latest_gen_.fetch_add(1u, std::memory_order_acq_rel);
    }

    void set_volume(float vol)
    {
        vol_.store(std::clamp(vol, 0.0f, 2.5f), std::memory_order_relaxed);
    }

    void set_paused(bool p)
    {
        paused_.store(p, std::memory_order_release);
    }

    void tick() {}

    void shutdown()
    {
        latest_gen_.fetch_add(1u, std::memory_order_acq_rel);
        {
            std::unique_lock<std::mutex> lk(req_mtx_);
            stop_loader_ = true;
            has_req_ = false;
        }
        req_cv_.notify_all();
        if (loader_thread_.joinable())
            loader_thread_.join();
    }
};
