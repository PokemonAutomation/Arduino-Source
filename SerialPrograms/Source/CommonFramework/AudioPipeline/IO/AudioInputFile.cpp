/*  Audio Input File
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#include <memory>
#include <QString>
#include <QUrl>
#include <QAudioBuffer>
#include <QAudioDecoder>
#include <QEventLoop>
#include <QTimer>
#include "3rdParty/QtWavFile/WavFile.h"
#include "Common/Cpp/Exceptions.h"
#include "CommonFramework/AudioPipeline/AudioFormat.h"
#include "CommonFramework/AudioPipeline/Tools/AudioFormatUtils.h"
#include "AudioFileLoader.h"
#include "AudioInputFile.h"

namespace PokemonAutomation{



bool probe_wav_native_format(const std::string& filename, QAudioFormat& out_format){
    WavFile wav_file;
    if (!wav_file.open(QString::fromStdString(filename))){
        return false;
    }
    out_format = wav_file.audioFormat();
    wav_file.close();
    if (out_format.channelCount() < 1 || out_format.sampleRate() < 1
        || out_format.sampleFormat() == QAudioFormat::SampleFormat::Unknown){
        return false;
    }
    return true;
}


bool probe_decoded_native_format_once(
    const std::string& filename, QAudioFormat& out_format,
    bool& finished_without_audio, bool& timed_out,
    QAudioDecoder::Error& error, std::string& error_string
){
    //  A QAudioDecoder started without a target format decodes in the
    //  source's native format, and the first decoded buffer carries that
    //  format. The probe runs a nested event loop on the calling thread
    //  until the first buffer, an error, or a 3 s timeout. The decoder is
    //  throwaway: only its output format is kept.
    QAudioDecoder decoder(nullptr);
    if (!decoder.isSupported()){
        return false;
    }
    decoder.setSource(QUrl::fromLocalFile(QString::fromStdString(filename)));

    QEventLoop loop;
    bool answered = false;
    bool got_format = false;
    finished_without_audio = false;
    QObject::connect(
        &decoder, &QAudioDecoder::bufferReady,
        &decoder, [&decoder, &out_format, &got_format, &answered, &loop]{
            const QAudioBuffer buffer = decoder.read();
            if (buffer.isValid() && buffer.format().isValid()){
                out_format = buffer.format();
                got_format = true;
            }
            answered = true;
            loop.quit();
        }
    );
    QObject::connect(
        &decoder, QOverload<QAudioDecoder::Error>::of(&QAudioDecoder::error),
        &decoder, [&answered, &loop](QAudioDecoder::Error){
            answered = true;
            loop.quit();
        }
    );
    QObject::connect(
        &decoder, &QAudioDecoder::finished,
        &decoder, [&decoder, &out_format, &got_format, &finished_without_audio, &answered, &loop]{
            //  finished() can arrive before every bufferReady (Qt 6.10.2):
            //  drain the decoder's queued buffers so the native format is
            //  captured from the first buffer, late or not.
            while (decoder.bufferAvailable()){
                const QAudioBuffer buffer = decoder.read();
                if (!buffer.isValid() || !buffer.format().isValid()){
                    break;
                }
                out_format = buffer.format();
                got_format = true;
            }
            finished_without_audio = !got_format;
            answered = true;
            loop.quit();
        }
    );

    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    decoder.start();

    //  The decoder can set `answered` inside `start()`: it reports a
    //  missing file as an error right away.
    if (!answered){
        timer.start(3000);
        loop.exec();
        timer.stop();
    }
    error = decoder.error();
    if (error != QAudioDecoder::NoError){
        error_string = decoder.errorString().toStdString();
    }
    decoder.stop();
    decoder.deleteLater();

    if (got_format){
        return true;
    }
    if (error == QAudioDecoder::NoError && !finished_without_audio){
        timed_out = true;
    }
    return false;
}



bool probe_decoded_native_format(const std::string& filename, QAudioFormat& out_format){
    //  The zero-buffer decode (Qt 6.10.2's finished-before-bufferReady race)
    //  is per-instance, so retry once with a fresh decoder; a decoder error
    //  or a timeout is deterministic for the file, so no point retrying.
    bool finished_without_audio = false;
    bool timed_out = false;
    QAudioDecoder::Error error = QAudioDecoder::NoError;
    std::string error_string;
    for (int attempt = 1; attempt <= 2; ++attempt){
        finished_without_audio = false;
        timed_out = false;
        error = QAudioDecoder::NoError;
        error_string.clear();
        if (probe_decoded_native_format_once(filename, out_format, finished_without_audio, timed_out, error, error_string)){
            return true;
        }
        if (!finished_without_audio || attempt == 2){
            break;
        }
    }
    if (error != QAudioDecoder::NoError){
        std::cout << "probe_decoded_native_format: decoder error for " << filename
            << ": " << error_string << std::endl;
    }else if (timed_out){
        std::cout << "probe_decoded_native_format: no decoded buffer within 3 s for " << filename
            << std::endl;
    }else{
        std::cout << "probe_decoded_native_format: decoder finished without producing any audio for "
            << filename << " (the decoder found no usable audio in the file)." << std::endl;
    }
    return false;
}


AudioInputFile::AudioInputFile(
    Logger& logger,
    const std::string& file, const QAudioFormat& format
)
    : m_source(std::make_unique<AudioFileLoader>(nullptr, file, format))
    , m_sample_type(sample_format_of(format))
    , m_sample_rate(format.sampleRate())
    , m_channels(format.channelCount())
    , m_frame_bytes(format.bytesPerFrame())
{
    logger.log("AudioInputFile(): " + dump_audio_format(format));
    connect(
        m_source.get(), &AudioFileLoader::buffer_ready,
        this, [this](const char* data, size_t len){
            on_buffer_ready(data, len);
        }
    );
    if (!m_source->start()){
        logger.log("AudioInputFile(): Unable to read audio file: " + file, COLOR_RED);
    }
}
AudioInputFile::~AudioInputFile(){}

void AudioInputFile::add_listener(Kernels::AudioPipeline::RawAudioStreamListener& listener){
    auto scope_check = m_sanitizer.check_scope();
    if (listener.sample_type() != m_sample_type){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Sample type doesn't match.");
    }
    if (listener.sample_rate() != m_sample_rate){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Sample rate doesn't match.");
    }
    if (listener.channels() != m_channels){
        throw InternalProgramError(nullptr, PA_CURRENT_FUNCTION, "Channel count doesn't match.");
    }
    m_listeners.add(listener);
}
void AudioInputFile::remove_listener(Kernels::AudioPipeline::RawAudioStreamListener& listener){
    auto scope_check = m_sanitizer.check_scope();
    m_listeners.remove(listener);
}

void AudioInputFile::on_buffer_ready(const char* data, size_t len){
    //  AudioFileLoader only emits whole multiples of the frame size, so the
    //  raw listeners can take the data as-is.
    m_listeners.run_method(
        &Kernels::AudioPipeline::RawAudioStreamListener::push_samples,
        len / m_frame_bytes,
        data
    );
}



}
