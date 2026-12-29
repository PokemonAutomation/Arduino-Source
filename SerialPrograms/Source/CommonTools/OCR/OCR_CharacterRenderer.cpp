/*  Character Renderer
 *
 *  From: https://github.com/PokemonAutomation/
 *
 *  All the use of Qt for drawing characters is in this file.
 */

#include <algorithm>
#include <utility>
#include <QByteArray>
#include <QImage>
#include <QPainter>
#include <QPainterPath>
#include <QPointF>
#include <QRawFont>
#include <QRectF>
#include <QString>
#include "Common/Cpp/CancellableScope.h"
#include "Common/Cpp/Exceptions.h"
#include "Common/Cpp/Filesystem/FileIO.h"
#include "OCR_CharacterRenderer.h"

namespace PokemonAutomation{
namespace OCR{

namespace{


//  Font size in pixels. An Asian character is about as wide and as tall as the font size. This
//  leaves a margin of about 2 pixels on each side of the image.
constexpr double FONT_PIXEL_SIZE = 44;


//  Given the path of a font file, load the font. See `render_characters()` for the exceptions.
QRawFont load_font(Logger& logger, const std::string& font_path){
    const std::string font_bytes = file_to_string(font_path);

    //  A font collection (.ttc) holds one font per language, and Qt would silently take the first.
    //  The languages draw some characters differently.
    if (font_bytes.starts_with("ttcf")){
        throw UserSetupError(
            logger,
            "This file is a collection of fonts. Please use a font file (.otf or .ttf) "
            "of a single language: " + font_path
        );
    }

    //  `QRawFont` uses only the data given to it. `QFont` could pick another installed font.
    //  Hinting moves strokes to whole pixels in a different way on each OS, so turn it off.
    QRawFont font(
        QByteArray::fromStdString(font_bytes), FONT_PIXEL_SIZE, QFont::PreferNoHinting
    );
    if (!font.isValid()){
        throw UserSetupError(logger, "Unable to load this file as a font: " + font_path);
    }
    logger.log(
        "Loaded font: " + font.familyName().toStdString() + ", " + font.styleName().toStdString()
    );
    return font;
}

//  Given a font and a character, return the outline of the character, relative to the start of its
//  baseline. Return an empty path if the font lacks the character.
QPainterPath get_character_outline(const QRawFont& font, char32_t character){
    const QList<quint32> glyph_indices = font.glyphIndexesForString(
        QString::fromUcs4(&character, 1)
    );
    //  Every font uses index 0 for its "missing character" symbol.
    if (glyph_indices.isEmpty() || glyph_indices[0] == 0){
        return QPainterPath();
    }
    QPainterPath outline = font.pathForGlyph(glyph_indices[0]);
    //  Fonts need this rule. With the default rule, overlapping strokes leave holes.
    outline.setFillRule(Qt::WindingFill);
    return outline;
}

//  Given the outline of a character, draw it in white on a black character image. `origin` is the
//  position of the start of the baseline in the image.
CharacterImage draw_character(
    char32_t character, const QPainterPath& outline, const QPointF& origin
){
    const int image_size = int(CHARACTER_IMAGE_SIZE);
    QImage image(image_size, image_size, QImage::Format_Grayscale8);
    image.fill(Qt::black);

    QPainter painter(&image);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.translate(origin);
    painter.fillPath(outline, Qt::white);
    painter.end();

    CharacterImage character_image;
    character_image.character = character;
    //  `QImage` can pad its rows, so copy row by row.
    for (int row = 0; row < image_size; row++){
        const uint8_t* row_pixels = image.constScanLine(row);
        std::copy(
            row_pixels, row_pixels + image_size,
            character_image.pixels.begin() + row * image_size
        );
    }
    return character_image;
}


}   //  namespace



RenderedCharacters render_characters(
    Logger& logger, CancellableScope& scope,
    const std::string& font_path,
    const std::u32string& characters
){
    const QRawFont font = load_font(logger, font_path);

    RenderedCharacters ret;
    std::u32string drawable_characters;
    std::vector<QPainterPath> outlines;
    //  The area that all the outlines cover together.
    QRectF covered_area;
    for (char32_t character : characters){
        scope.throw_if_cancelled();
        QPainterPath outline = get_character_outline(font, character);
        if (outline.isEmpty()){
            ret.missing_characters += character;
            continue;
        }
        covered_area |= outline.boundingRect();
        drawable_characters += character;
        outlines.emplace_back(std::move(outline));
    }

    //  Draw all the characters from the same origin. Centering each one on its own would lose
    //  where its strokes are, e.g. at the top or at the bottom.
    const double image_center = CHARACTER_IMAGE_SIZE / 2.0;
    const QPointF origin = QPointF(image_center, image_center) - covered_area.center();
    for (size_t c = 0; c < outlines.size(); c++){
        scope.throw_if_cancelled();
        ret.images.emplace_back(draw_character(drawable_characters[c], outlines[c], origin));
    }
    return ret;
}


}
}
