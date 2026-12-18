/*  Audio Source Descriptor
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_AudioPipeline_AudioSourceDescriptor_H
#define PokemonAutomation_AudioPipeline_AudioSourceDescriptor_H

#include <memory>
#include <string>
#include <vector>

namespace PokemonAutomation{

class Logger;
class JsonValue;
class AudioSource;
class AudioInputChoice;



enum class AudioSourceType{
    None,
    File,
    Device,
};


class AudioSourceDescriptor{
public:
    const AudioSourceType type;

    AudioSourceDescriptor(AudioSourceType p_type)
        : type(p_type)
    {}
    virtual ~AudioSourceDescriptor() = default;

public:
    virtual bool should_reload() const{ return false; }
    virtual bool operator==(const AudioSourceDescriptor& x) const = 0;
    virtual std::string display_name() const = 0;

    virtual std::vector<AudioInputChoice> supported_formats() const = 0;
    virtual bool sanitize_desired_format(Logger& logger, AudioInputChoice& format) const = 0;

public:
    //  After user selects a source on the UI, this does any optional additional
    //  interaction (e.g. a file selection dialog) and returns a replacement
    //  descriptor carrying the result. Returns nullptr when no replacement is
    //  needed (the selected descriptor is used as-is). Descriptors are immutable
    //  once published, so this never mutates "this".
    virtual std::shared_ptr<const AudioSourceDescriptor> run_post_select() const { return nullptr; }
    virtual JsonValue to_json() const = 0;

    //  Constructs a fresh, fully-loaded descriptor from a JSON config. This is
    //  the only way descriptors are created from JSON; there is no in-place
    //  load_json(), so a published descriptor is never mutated.
    static std::shared_ptr<const AudioSourceDescriptor> from_json(AudioSourceType type, const JsonValue& json);

public:
    virtual std::unique_ptr<AudioSource> make_AudioSource(
        Logger& logger,
        const AudioInputChoice& format
    ) const = 0;
};









}
#endif
