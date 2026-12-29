/*  Cropped Image Dictionary Matcher
 *
 *  From: https://github.com/PokemonAutomation/
 *
 */

#ifndef PokemonAutomation_CommonTools_CroppedImageDictionaryMatcher_H
#define PokemonAutomation_CommonTools_CroppedImageDictionaryMatcher_H

#include <limits>
#include <vector>
#include "ImageMatchResult.h"
#include "ExactImageMatcher.h"

namespace PokemonAutomation{
namespace ImageMatch{

//  Similar to `ExactImageDictionaryMatcher` but will crop out the candidates based on
//  background pixel colors before matching.
class CroppedImageDictionaryMatcher{
public:
    //  `max_aspect_ratio_factor`: `match()` skips the templates whose width / height ratio
    //  differs from the ratio of the cropped image by more than this factor. E.g. with a
    //  factor of 1.5, a crop of aspect ratio `s` only matches with templates with aspect
    //  ratio ranging between `0.6667s` and `1.5s`.
    //  By default, no template is skipped.
    CroppedImageDictionaryMatcher(
        const WeightedExactImageMatcher::InverseStddevWeight& weight = WeightedExactImageMatcher::InverseStddevWeight(),
        double max_aspect_ratio_factor = std::numeric_limits<double>::infinity()
    );
    virtual ~CroppedImageDictionaryMatcher() = default;

    //  Add an image template.
    //  `trim`: whether to trim the transparent border of `image_template`. Set it to false to
    //  keep the size of the raw template, which can be useful when matching a sub-region of the
    //  cropped candidates.
    //
    //  To match the interior of an icon (excluding the noisy border), we can first make sure
    //  the template has the same shape as the object on the image we can crop out and the
    //  template has no transparent borders (it fits tightly to the opaque pixels inside).
    //  Then we remove the border from the template and call `add(..., false)`. During matching,
    //  we crop out the icon from the background, and run `match()`. Since the interior of the
    //  crop and the interior of the template align, it computes the correct match score based
    //  only on the opaque interior pixels chosen by the template.
    void add(const std::string& slug, const ImageViewRGB32& image_template, bool trim = true);

    ImageMatchResult match(const ImageViewRGB32& image, double alpha_spread) const;


protected:
    //  Return potential crops for this image.
    virtual std::vector<ImageViewRGB32> get_crop_candidates(const ImageViewRGB32& image) const = 0;


private:
    WeightedExactImageMatcher::InverseStddevWeight m_weight;
    double m_max_aspect_ratio_factor;
    std::map<std::string, WeightedExactImageMatcher> m_database;
};


}
}
#endif
