#include "lab_visual.hpp"

#ifdef NDEBUG
#undef NDEBUG
#endif
#include <algorithm>
#include <cassert>
#include <filesystem>

namespace {
constexpr int width = 60;
constexpr int height = 52;
const md::ScreenRect rect{-300, 420, -300 + width, 420 + height};

lab::CapturedImage terrain() {
    lab::CapturedImage frame;
    frame.width = width;
    frame.height = height;
    frame.bgra.resize(width * height * 4);
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            auto* pixel = &frame.bgra[(y * width + x) * 4];
            pixel[0] = static_cast<uint8_t>(20 + y);
            pixel[1] = static_cast<uint8_t>(30 + x);
            pixel[2] = 40;
            pixel[3] = 255;
        }
    }
    frame.capturedOk = true;
    frame.method = "Fixture";
    lab::evaluateImageValidity(frame);
    assert(frame.validContent);
    return frame;
}

void line(lab::CapturedImage& frame, int x0, int x1, int y) {
    for (int x = x0; x <= x1; ++x) {
        auto* pixel = &frame.bgra[(y * width + x) * 4];
        pixel[0] = pixel[1] = pixel[2] = 245;
    }
}
}

int main() {
    auto black = terrain();
    for (size_t i = 0; i < black.bgra.size(); i += 4) black.bgra[i] = black.bgra[i + 1] = black.bgra[i + 2] = 0;
    lab::evaluateImageValidity(black);
    assert(!black.validContent && black.invalidReason == "all_black_frame");
    auto solid = black;
    for (size_t i = 0; i < solid.bgra.size(); i += 4) solid.bgra[i + 1] = 192;
    lab::evaluateImageValidity(solid);
    assert(!solid.validContent && solid.invalidReason == "uniform_solid_frame");

    const auto clean = terrain();
    auto after = clean;
    line(after, 8, 48, 20);
    after.qpcTimestamp = 192837;
    after.captureTimeMs = 19.2837;
    lab::TrialSpec t;
    t.intendedStrokes = {{{rect.left + 8.0, rect.top + 20.0}, {rect.left + 48.0, rect.top + 20.0}}};
    lab::CapturedImage overlay;
    const auto full = lab::evaluateVisualTrial(t, rect, after, &clean, &clean, 3000.0, &overlay);
    assert(full.captureValid && full.strokes.size() == 1 && full.strokes[0].intendedLengthPx == 40);
    assert(full.detectedInkPixels == 41 && full.strokeCompletenessRatio == 1 && full.endpointErrorPx == 0);
    assert(!full.contaminationDetected && !full.fadeWarning);
    assert(overlay.hasPixels() && overlay.bgra != after.bgra);
    assert(overlay.qpcTimestamp == after.qpcTimestamp && overlay.captureTimeMs == after.captureTimeMs);

    auto truncated = clean;
    line(truncated, 18, 36, 20);
    const auto partial = lab::evaluateVisualTrial(t, rect, truncated, &clean, &clean, 3001.0);
    assert(partial.fadeWarning && partial.strokeCompletenessRatio < 1);
    assert(partial.missingInitialPx == 6 && partial.missingTerminalPx == 8 && partial.endpointErrorPx == 12);

    auto split = t;
    split.intendedStrokes = {
        {{rect.left + 8.0, rect.top + 20.0}, {rect.left + 16.0, rect.top + 20.0}},
        {{rect.left + 40.0, rect.top + 20.0}, {rect.left + 48.0, rect.top + 20.0}},
    };
    auto separated = clean;
    line(separated, 8, 16, 20);
    line(separated, 40, 48, 20);
    assert(lab::evaluateVisualTrial(split, rect, separated, &clean, &clean, 0).unintendedConnectors == 0);
    assert(lab::evaluateVisualTrial(split, rect, after, &clean, &clean, 0).unintendedConnectors == 1);

    auto corners = t;
    corners.intendedStrokes[0] = {{rect.left + 8.0, rect.top + 20.0}, {rect.left + 20.0, rect.top + 20.0},
                                  {rect.left + 36.0, rect.top + 20.0}, {rect.left + 48.0, rect.top + 20.0}};
    corners.intendedVertices = {
        {0, 1, 0.0, 0.0, 0, 0, 0.0, "vertex_peak"}, {0, 2, 0.0, 0.0, 0, 0, 0.0, "vertex_trough"},
    };
    const auto fittedCorners = lab::evaluateVisualTrial(corners, rect, after, &clean, &clean, 0);
    assert(fittedCorners.retainedVertexPct == 100 && fittedCorners.cornerDeviationPx == 0);

    const auto dirty = lab::evaluateVisualTrial(t, rect, after, &after, &clean, 0);
    assert(dirty.captureValid && dirty.contaminationDetected && dirty.baselineContaminationRatio == 1);
    assert(dirty.detectedInkPixels == 0 && dirty.missingStrokes == 1);

    auto malformed = clean;
    malformed.bgra.pop_back();
    assert(!lab::computeFrameDiff(clean, malformed).comparable);
    const auto badBaseline = lab::evaluateVisualTrial(t, rect, after, &malformed, &clean, 0);
    assert(!badBaseline.captureValid && badBaseline.invalidReason == "invalid_baseline");
    lab::evaluateImageValidity(malformed);
    assert(!malformed.validContent && malformed.invalidReason == "invalid_buffer_size");
    const auto rejected = lab::evaluateVisualTrial(t, rect, black, &clean, &clean, 0, &overlay);
    assert(!rejected.captureValid && rejected.invalidReason == "all_black_frame" && !overlay.hasPixels());
    const md::ScreenRect lineCrop{8, 20, 49, 21};
    const auto diff = lab::computeFrameDiff(clean, after, &lineCrop);
    assert(diff.comparable && diff.changedPixelFraction == 1 && diff.brightIncreaseFraction == 1);

    const auto svg = lab::generateIntendedReferenceSvg({t}, rect, "A&B < trial", 2);
    assert(svg.find("width=\"120\" height=\"104\" viewBox=\"0 0 60 52\"") != std::string::npos);
    assert(svg.find("points=\"8,20 48,20\"") != std::string::npos);
    assert(svg.find("A&amp;B &lt; trial") != std::string::npos);
    const auto reference = lab::renderIntendedReferencePng({t}, rect, L"Fixture", 2);
    assert(reference.capturedOk && reference.validContent && reference.width == 120 && reference.height == 104);
    const auto refLine = (40 * reference.width + 56) * 4;
    const auto refBackground = (40 * reference.width + 55) * 4;
    assert(reference.bgra[refLine] > 64 && reference.bgra[refLine + 1] > 64);
    assert(reference.bgra[refBackground + 3] == 255);

    std::vector<uint8_t> png;
    assert(lab::encodeImagePngToMemory(after, png));
    const std::vector<uint8_t> signature{137, 80, 78, 71, 13, 10, 26, 10};
    assert(png.size() > signature.size() && std::equal(signature.begin(), signature.end(), png.begin()));
    assert(!lab::encodeImagePngToMemory(malformed, png) && png.empty());

    const auto path = std::filesystem::temp_directory_path() /
                      (L"lab_visual_fixture_" + std::to_wstring(GetCurrentProcessId()) + L".png");
    assert(lab::saveImagePngToFile(after, path.wstring()));
    lab::CapturedImage fromFile;
    const bool loaded = lab::loadImagePngFromFile(path.wstring(), fromFile);
    std::filesystem::remove(path);
    assert(loaded && fromFile.validContent && fromFile.method == "FileLoad");
    assert(fromFile.bgra == after.bgra && fromFile.qpcTimestamp == 0 && fromFile.captureTimeMs == 0);
}
