/*  Audio Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *      AudioSession represents a live audio session. It holds onto the audio
 *  input/output sessions which can be asynchronously set at any time.
 *
 *  This class is not responsible for any UI. However, any changes made to this
 *  class will be forwarded to any UI components that are attached to it.
 *
 *  The UI that allows a user to control this class is in AudioSelectorWidget.
 *  The actual display of the audio spectrum is in AudioDisplayWidget.
 *
 */

#ifndef PokemonAutomation_AudioPipeline_AudioSession_H
#define PokemonAutomation_AudioPipeline_AudioSession_H

#include "Common/Cpp/ListenerSet.h"
#include "Common/Cpp/Concurrency/SpinLock.h"
#include "Common/Cpp/Concurrency/Watchdog.h"
#include "Spectrum/FFTStreamer.h"
#include "Spectrum/AudioSpectrumHolder.h"
#include "AudioFeed.h"
#include "AudioPassthroughPair.h"
#include "AudioOption.h"

namespace PokemonAutomation{

class Logger;


class AudioSession final : public AudioFeed, private FFTListener, private WatchdogCallback{
public:
    using WorkingAudioStreamListener = Kernels::AudioPipeline::WorkingAudioStreamListener;

    struct StateListener{
        virtual void pre_input_change(){}
        virtual void post_input_change(
            const std::shared_ptr<const AudioSourceDescriptor>& source,
            const AudioInputChoice& choice
        ){}
        virtual void post_output_change(const AudioDeviceInfo& device){}
        virtual void post_volume_change(double volume){}
        virtual void post_display_change(AudioOption::AudioDisplayType display){}
    };
    void add_state_listener(StateListener& listener);
    void remove_state_listener(StateListener& listener);

    //  Attach a listener that receives the working audio stream (float)
    //  converted to the requested format. See AudioPassthroughPair.
    void add_working_stream_listener(const AudioFormat& format, WorkingAudioStreamListener& listener);
    void remove_working_stream_listener(WorkingAudioStreamListener& listener);

    void add_spectrum_listener(AudioSpectrumHolder::Listener& listener);
    void remove_spectrum_listener(AudioSpectrumHolder::Listener& listener);


public:
    ~AudioSession();
    AudioSession(Logger& logger, AudioOption& option);

    void save(AudioOption& option) const;
    void load(const AudioOption& option);

    Logger& logger(){ return m_logger; }

    std::shared_ptr<const AudioSourceDescriptor> input_source() const;
    AudioInputChoice input_choice() const;

    AudioDeviceInfo output_device() const;
    double output_volume() const;

    AudioOption::AudioDisplayType display_type() const;
    AudioSpectrumHolder& spectrums(){ return m_spectrum_holder; }

    void clear_audio_input();
    void set_audio_input(const std::shared_ptr<const AudioSourceDescriptor>& source);
    void set_input_choice(const AudioInputChoice& choice);

    void clear_audio_output();
    void set_audio_output(AudioDeviceInfo info);
    void set_volume(double volume);
    void set_display(AudioOption::AudioDisplayType display);


public:
    virtual void reset() override;
    virtual std::vector<AudioSpectrum> spectrums_since(uint64_t starting_seqnum) override;
    virtual std::vector<AudioSpectrum> spectrums_latest(size_t num_last_spectrums) override;
    virtual void add_overlay(uint64_t starting_seqnum, size_t end_seqnum, Color color) override;


private:
    virtual void on_fft(size_t sample_rate, std::shared_ptr<const AlignedVector<float>> fft_output) override;
    virtual void on_watchdog_timeout() override;

    bool sanitize_choice();

    void signal_pre_input_change();
    void signal_post_input_change();
    void signal_post_output_change();


private:
    Logger& m_logger;
    AudioOption& m_option;
    AudioSpectrumHolder m_spectrum_holder;
    std::unique_ptr<AudioPassthroughPair> m_devices;

    mutable Mutex m_lock;
    //  Short-duration lock protecting m_option only. m_lock is the general
    //  state-change lock (held across device configuration and listener
    //  callbacks). Acquisition order when both are needed:
    //      m_lock -> m_option_lock.
    //  SpinLockMRSW is not reentrant, so m_option_lock must never be held
    //  across a listener callback or another m_option_lock acquisition.
    mutable SpinLockMRSW m_option_lock;

    ListenerSet<StateListener> m_listeners;

};



}
#endif
