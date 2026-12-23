/*  Audio Session
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include "Common/Cpp/Logging/AbstractLogger.h"
#include "CommonFramework/GlobalServices.h"
#include "CommonFramework/GlobalSettingsPanel.h"
#include "Backends/AudioPassthroughPairQtThread.h"
#include "Sources/AudioSource_Null.h"
#include "AudioPipelineOptions.h"
#include "AudioSession.h"

//#include <iostream>
//using std::cout;
//using std::endl;

namespace PokemonAutomation{






void AudioSession::add_state_listener(StateListener& listener){
    m_listeners.add(listener);
}
void AudioSession::remove_state_listener(StateListener& listener){
    m_listeners.remove(listener);
}
void AudioSession::add_working_stream_listener(
    const AudioFormat& format, WorkingAudioStreamListener& listener
){
    m_devices->add_listener(format, listener);
}
void AudioSession::remove_working_stream_listener(WorkingAudioStreamListener& listener){
    m_devices->remove_listener(listener);
}
void AudioSession::add_spectrum_listener(AudioSpectrumHolder::Listener& listener){
    m_spectrum_holder.add_listener(listener);
}
void AudioSession::remove_spectrum_listener(AudioSpectrumHolder::Listener& listener){
    m_spectrum_holder.remove_listener(listener);
}



AudioSession::AudioSession(Logger& logger, AudioOption& option)
     : m_logger(logger)
     , m_option(option)
     , m_devices(new AudioPassthroughPairQtThread(logger))
{
    AudioSession::reset();
    m_devices->add_listener(*this);

    uint8_t watchdog_timeout = GlobalSettings::instance().AUDIO_PIPELINE->AUTO_RESET_SECONDS;
    if (watchdog_timeout != 0){
        global_watchdog().add(*this, std::chrono::seconds(watchdog_timeout));
    }
}
AudioSession::~AudioSession(){
    global_watchdog().remove(*this);
    m_devices->remove_listener(*this);
}


void AudioSession::save(AudioOption& option) const{
    //  Pure m_option copy; short lock, no state change.
    ReadSpinLock lg(m_option_lock);
    option = m_option;
}
void AudioSession::load(const AudioOption& option){
    //  `option` is an independent external source, stable for the lifetime of this
    //  call, so it is read without m_option_lock (which only protects the internal
    //  m_option). m_lock is the state-change lock: it serializes this load against
    //  other state changes and is held across the (potentially slow) device
    //  configuration. m_option_lock is taken only for the single locked write that
    //  persists the result into m_option. The listeners run outside both locks.
    std::shared_ptr<const AudioSourceDescriptor> input_source = option.m_input_source;
    AudioInputChoice input_choice = option.m_input_choice;
    AudioDeviceInfo output_device = option.m_output_device;
    double volume = option.m_volume;
    AudioOption::AudioDisplayType display_type = option.m_display_type;

    {
        std::lock_guard<Mutex> lg(m_lock);
        signal_pre_input_change();

        bool ok = input_source &&
            input_source->sanitize_desired_format(m_logger, input_choice);
        if (ok){
            m_devices->set_audio_source(input_source, input_choice);
        }else{
            m_devices->clear_audio_source();
        }

        m_devices->set_audio_sink(output_device, volume);

        //  Persist the loaded option (with the sanitized input choice) into the
        //  session: the single locked write.
        {
            WriteSpinLock olg(m_option_lock);
            m_option = option;
            m_option.m_input_choice = input_choice;
        }
    }

    m_listeners.run_method(&StateListener::post_input_change, input_source, input_choice);
    m_listeners.run_method(&StateListener::post_output_change, output_device);
    m_listeners.run_method(&StateListener::post_volume_change, volume);
    m_listeners.run_method(&StateListener::post_display_change, display_type);
}
std::shared_ptr<const AudioSourceDescriptor> AudioSession::input_source() const{
    ReadSpinLock lg(m_option_lock);
    return m_option.input_source();
}
AudioInputChoice AudioSession::input_choice() const{
    ReadSpinLock lg(m_option_lock);
    return m_option.m_input_choice;
}
AudioDeviceInfo AudioSession::output_device() const{
    ReadSpinLock lg(m_option_lock);
    return m_option.m_output_device;
}
double AudioSession::output_volume() const{
    ReadSpinLock lg(m_option_lock);
    return m_option.m_volume;
}
AudioOption::AudioDisplayType AudioSession::display_type() const{
    ReadSpinLock lg(m_option_lock);
    return m_option.m_display_type;
}


void AudioSession::clear_audio_input(){
    set_audio_input(std::make_unique<AudioSourceDescriptor_Null>());
}
void AudioSession::set_audio_input(const std::shared_ptr<const AudioSourceDescriptor>& source){
    std::lock_guard<Mutex> lg(m_lock);
    m_logger.log("Setting audio input to: " + source->display_name());
    signal_pre_input_change();

//    cout << "set_audio_input(): " << (int)source->type << endl;

    bool ok;
    AudioInputChoice choice;
    {
        WriteSpinLock olg(m_option_lock);
        m_option.set_input(source);
        m_option.m_input_source = source;
        m_option.m_input_choice = AudioInputChoice();
        ok = source->sanitize_desired_format(m_logger, m_option.m_input_choice);
        choice = m_option.m_input_choice;
    }
    //  The device call below runs outside m_option_lock (it can be slow).
    if (ok){
        m_devices->set_audio_source(source, choice);
    }else{
        m_devices->clear_audio_source();
    }

    signal_post_input_change();

    //  We need to do this at the end.
    //  The previous line "signal_post_input_change()" is what will shut off the
    //  audio stream. If we clear the history before that, a race condition can
    //  add another spectrum to the history before the stream actually stops.
    //  When this happens, we will be left with a non-empty history which will
    //  be displayed as a non-moving freq-bars or spectrum instead of black.
    m_spectrum_holder.clear();
}
void AudioSession::set_input_choice(const AudioInputChoice& choice){
    std::lock_guard<Mutex> lg(m_lock);
    signal_pre_input_change();
    //  Set the choice and sanitize it under m_option_lock, then snapshot the
    //  (sanitized) values for the device call, which runs outside the lock.
    std::shared_ptr<const AudioSourceDescriptor> source;
    AudioInputChoice sanitized_choice;
    bool ok;
    {
        WriteSpinLock olg(m_option_lock);
        m_option.m_input_choice = choice;
        ok = sanitize_choice();
        source = m_option.m_input_source;
        sanitized_choice = m_option.m_input_choice;
    }
    if (ok){
        m_devices->set_audio_source(source, sanitized_choice);
    }else{
        m_devices->clear_audio_source();
    }
    signal_post_input_change();
}
void AudioSession::clear_audio_output(){
    std::lock_guard<Mutex> lg(m_lock);
    m_logger.log("Clearing audio output...");
    m_devices->clear_audio_sink();
    {
        WriteSpinLock olg(m_option_lock);
        m_option.m_output_device = AudioDeviceInfo();
    }
    signal_post_output_change();
}
void AudioSession::set_audio_output(AudioDeviceInfo info){
    std::lock_guard<Mutex> lg(m_lock);
    m_logger.log("Setting audio output to: " + info.display_name());
    double volume;
    {
        ReadSpinLock olg(m_option_lock);
        volume = m_option.m_volume;
    }
    m_devices->set_audio_sink(info, volume);
    {
        WriteSpinLock olg(m_option_lock);
        m_option.m_output_device = std::move(info);
    }
    signal_post_output_change();
}
void AudioSession::set_volume(double volume){
    {
        std::lock_guard<Mutex> lg(m_lock);
        {
            ReadSpinLock olg(m_option_lock);
            if (m_option.m_volume == volume){
                return;
            }
        }
        m_devices->set_sink_volume(volume);
        {
            WriteSpinLock olg(m_option_lock);
            m_option.m_volume = volume;
        }
    }
    m_listeners.run_method(&StateListener::post_volume_change, volume);
}
void AudioSession::set_display(AudioOption::AudioDisplayType display){
    {
        std::lock_guard<Mutex> lg(m_lock);
        {
            ReadSpinLock olg(m_option_lock);
            if (m_option.m_display_type == display){
                return;
            }
        }
        {
            WriteSpinLock olg(m_option_lock);
            m_option.m_display_type = display;
        }
    }
    m_listeners.run_method(&StateListener::post_display_change, display);
}

//  The helpers below read/write m_option, so the caller must hold m_option_lock.
bool AudioSession::sanitize_choice(){
    return m_option.m_input_source &&
        m_option.m_input_source->sanitize_desired_format(m_logger, m_option.m_input_choice);
}
void AudioSession::signal_pre_input_change(){
    m_listeners.run_method(&StateListener::pre_input_change);
}
void AudioSession::signal_post_input_change(){
    //  Snapshot m_option under m_option_lock, then run the listeners outside it
    //  (m_option_lock is not held across a listener callback).
    std::shared_ptr<const AudioSourceDescriptor> source;
    AudioInputChoice choice;
    {
        ReadSpinLock lg(m_option_lock);
        source = m_option.m_input_source;
        choice = m_option.m_input_choice;
    }
    m_listeners.run_method(
        &StateListener::post_input_change,
        source,
        choice
    );
}
void AudioSession::signal_post_output_change(){
    AudioDeviceInfo device;
    {
        ReadSpinLock lg(m_option_lock);
        device = m_option.output_device();
    }
    m_listeners.run_method(&StateListener::post_output_change, device);
}



void AudioSession::reset(){
    std::lock_guard<Mutex> lg(m_lock);
    m_logger.log("AudioSession::reset()");
    signal_pre_input_change();
    //  Snapshot m_option under m_option_lock; m_devices->reset() runs outside it.
    std::shared_ptr<const AudioSourceDescriptor> input_source;
    AudioInputChoice input_choice;
    AudioDeviceInfo output_device;
    double volume;
    {
        ReadSpinLock olg(m_option_lock);
        input_source = m_option.m_input_source;
        input_choice = m_option.m_input_choice;
        output_device = m_option.m_output_device;
        volume = m_option.m_volume;
    }
    m_devices->reset(
        input_source,
        input_choice,
        output_device, volume
    );
    signal_post_input_change();
}
std::vector<AudioSpectrum> AudioSession::spectrums_since(uint64_t starting_seqnum){
    return m_spectrum_holder.spectrums_since(starting_seqnum);
}
std::vector<AudioSpectrum> AudioSession::spectrums_latest(size_t num_last_spectrums){
    return m_spectrum_holder.spectrums_latest(num_last_spectrums);
}
void AudioSession::add_overlay(uint64_t starting_seqnum, size_t end_seqnum, Color color){
    m_spectrum_holder.add_overlay(starting_seqnum, end_seqnum, color);
}


void AudioSession::on_fft(size_t sample_rate, std::shared_ptr<const AlignedVector<float>> fft_output){
    m_spectrum_holder.push_spectrum(sample_rate, std::move(fft_output));
    global_watchdog().delay(*this);
}
void AudioSession::on_watchdog_timeout(){
//    m_logger.log("AudioSession::on_watchdog_timeout()", COLOR_RED);
    //  This runs on the watchdog thread, so m_option must be read under
    //  m_option_lock. (reset() takes the locks itself, so the check is in its own
    //  scope.)
    {
        ReadSpinLock lg(m_option_lock);
        if (m_option.m_input_source == nullptr ||
            m_option.m_input_source->type == AudioSourceType::None
        ){
            return;
        }
    }

    uint8_t watchdog_timeout = GlobalSettings::instance().AUDIO_PIPELINE->AUTO_RESET_SECONDS;
    m_logger.log("No audio detected for " + std::to_string(watchdog_timeout) + " seconds...", COLOR_RED);

    if (watchdog_timeout == 0){
        return;
    }
    m_logger.log("Resetting the audio...", COLOR_GREEN);
    reset();
}








}
