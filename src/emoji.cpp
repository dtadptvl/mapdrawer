#include "emoji.hpp"

#include <algorithm>
#include <cmath>

namespace md {
namespace {
using Paths = std::vector<Stroke>;
const Stroke face{{.12,.25},{.29,.10},{.50,.05},{.71,.10},{.88,.25},{.95,.50},{.88,.75},
                  {.71,.90},{.50,.95},{.29,.90},{.12,.75},{.05,.50},{.12,.25}};
const Stroke smile{{.28,.59},{.38,.72},{.50,.75},{.62,.72},{.72,.59}};
const Stroke frown{{.29,.75},{.39,.64},{.50,.61},{.61,.64},{.71,.75}};
const Stroke leftEye{{.33,.36},{.33,.44}};
const Stroke rightEye{{.67,.36},{.67,.44}};
const Stroke laughLeft{{.23,.44},{.33,.34},{.43,.44}};
const Stroke laughRight{{.57,.44},{.67,.34},{.77,.44}};
const Stroke grin{{.25,.55},{.75,.55},{.68,.72},{.54,.80},{.43,.80},{.31,.71},{.25,.55}};
// Keep the laugh tears outside the cheek perimeter. In the first live
// candidate, short open tear marks read as small horns on the face outline.
const Stroke laughTear{{.031,.45},{-.070,.53},{-.089,.60},{-.041,.65},
                       {.014,.62},{.031,.55},{.031,.45}};
const Stroke heart{{.50,.91},{.10,.55},{.04,.35},{.11,.17},{.27,.10},{.40,.14},{.50,.28},
                   {.60,.14},{.73,.10},{.89,.17},{.96,.35},{.90,.55},{.50,.91}};
const Stroke thumb{{.12,.88},{.12,.47},{.34,.47},{.44,.33},{.50,.11},{.58,.05},{.68,.11},
                   {.67,.38},{.88,.38},{.98,.49},{.92,.77},{.83,.88},{.12,.88}};
const Stroke cuff{{.34,.47},{.34,.88}};

Stroke transform(const Stroke& s, double x, double y, double sx, double sy) {
    Stroke out;
    out.reserve(s.size());
    for (auto p : s) out.push_back({x + p.x*sx, y + p.y*sy});
    return out;
}
Stroke drop(double x, double y, double w=.12, double h=.21) {
    return {{x,y},{x+w*.53,y+h*.63},{x+w*.40,y+h*.93},{x,y+h},
            {x-w*.40,y+h*.93},{x-w*.53,y+h*.63},{x,y}};
}
Paths expression(Paths features) {
    features.insert(features.begin(), face);
    return features;
}
Paths tilted(Paths p) {
    // A tilted roll is visually distinct from the upright Haha silhouette.
    for (auto& stroke : p) for (auto& v : stroke) {
        const double x=v.x-.5, y=v.y-.5;
        v={.5+.83*x-.55*y,.5+.55*x+.83*y};
    }
    return p;
}
double distance(Vec2 a, Vec2 b) { return std::hypot(a.x-b.x,a.y-b.y); }
bool samePixel(Vec2 a, Vec2 b) { return std::lround(a.x)==std::lround(b.x) && std::lround(a.y)==std::lround(b.y); }
} // namespace

const std::array<EmojiDef, kEmojiCount>& emojiCatalog() {
    static const std::array<EmojiDef, kEmojiCount> catalog{{
        {"like",L"\U0001F44D",L"Like",{thumb,cuff},.49},
        {"dislike",L"\U0001F44E",L"Dislike",{transform(thumb,0,1,1,-1),transform(cuff,0,1,1,-1)},.49},
        {"love",L"\u2764\uFE0F",L"Love",{heart},.50},
        {"haha",L"\U0001F602",L"Haha",expression({laughLeft,laughRight,grin,
            laughTear,transform(laughTear,1,0,-1,1)}),.53},
        {"sad",L"\U0001F622",L"Sad",expression({leftEye,rightEye,frown,drop(.75,.45,.14,.25)}),.47},
        {"angry",L"\U0001F621",L"Angry",expression({
            {{.21,.28},{.40,.43},{.32,.42},{.30,.49}},
            {{.79,.28},{.60,.43},{.68,.42},{.70,.49}},
            {{.27,.76},{.37,.61},{.63,.61},{.73,.76},{.50,.70},{.27,.76}}}),.48},
        {"wow",L"\U0001F62E",L"Wow",expression({
            {{.30,.32},{.30,.43}},{{.70,.32},{.70,.43}},
            {{.50,.51},{.61,.56},{.65,.68},{.60,.79},{.50,.82},{.40,.79},{.35,.68},{.39,.56},{.50,.51}}}),.46},
        {"grinning",L"\U0001F600",L"Grinning",expression({leftEye,rightEye,grin}),.46},
        {"wink",L"\U0001F609",L"Wink",expression({leftEye,laughRight,smile}),.46},
        {"cool",L"\U0001F60E",L"Cool",expression({
            {{.08,.33},{.44,.33},{.42,.49},{.36,.54},{.24,.54},{.17,.47},{.16,.33}},
            {{.44,.38},{.56,.38},{.56,.33},{.92,.33},{.84,.33},{.83,.47},{.76,.54},{.64,.54},{.58,.49},{.56,.33}},
            smile}),.49},
        {"heart-eyes",L"\U0001F60D",L"Heart eyes",expression({
            transform(heart,.19,.27,.25,.24),transform(heart,.56,.27,.25,.24),smile}),.52},
        {"kiss",L"\U0001F618",L"Kiss",expression({
            leftEye,{{.59,.40},{.67,.34},{.76,.38}},
            {{.43,.58},{.53,.58},{.56,.64},{.50,.68},{.56,.73},{.52,.79},{.43,.78}},
            transform(heart,.72,.62,.32,.30)}),.52},
        {"sobbing",L"\U0001F62D",L"Sobbing",expression({
            laughLeft,laughRight,{{.33,.43},{.32,.83},{.24,1.02}},{{.67,.43},{.68,.83},{.76,1.02}},
            {{.39,.64},{.50,.53},{.61,.64},{.60,.78},{.40,.78},{.39,.64}}}),.50},
        {"rofl",L"\U0001F923",L"Rolling laugh",tilted(expression({
            {{.23,.43},{.32,.36},{.40,.40}},{{.55,.45},{.65,.36},{.75,.43}},grin,
            laughTear,transform(laughTear,1,0,-1,1)})),.53},
        {"neutral",L"\U0001F610",L"Neutral",expression({leftEye,rightEye,{{.31,.66},{.69,.66}}}),.45},
        {"bullseye",L"\U0001F3AF",L"Bullseye",{
            {{.45,.10},{.64,.15},{.78,.29},{.83,.48},{.78,.67},{.64,.81},{.45,.86},
             {.26,.81},{.12,.67},{.07,.48},{.12,.29},{.26,.15},{.45,.10}},
            {{.45,.28},{.59,.34},{.65,.48},{.59,.62},{.45,.68},{.31,.62},{.25,.48},{.31,.34},{.45,.28}},
            {{.98,.02},{.45,.48}},{{.50,.31},{.45,.48},{.62,.46}}},.53},
        {"sleepy",L"\U0001F634",L"Sleeping",expression({
            {{.23,.38},{.32,.46},{.43,.38}},{{.57,.38},{.68,.46},{.77,.38}},
            {{.46,.64},{.54,.64},{.58,.71},{.54,.78},{.46,.78},{.42,.71},{.46,.64}},
            {{.78,.06},{.98,.06},{.80,.23},{1.01,.23}}}),.52},
        {"sweat",L"\U0001F605",L"Sweat smile",expression({
            laughLeft,{{.57,.41},{.65,.35},{.72,.42}},grin,drop(.90,.06,.15,.29)}),.51},
        {"skull",L"\U0001F480",L"Skull",{
            {{.30,.94},{.28,.74},{.13,.64},{.08,.46},{.14,.24},{.29,.09},{.50,.04},{.71,.09},{.86,.24},{.92,.46},
             {.87,.64},{.72,.74},{.70,.94},{.30,.94}},
            {{.23,.35},{.39,.33},{.42,.50},{.26,.52},{.23,.35}},{{.61,.33},{.77,.35},{.74,.52},{.58,.50},{.61,.33}},
            {{.44,.64},{.50,.55},{.56,.64},{.44,.64}},{{.43,.86},{.43,.94}},{{.57,.86},{.57,.94}}},.51},
        {"fire",L"\U0001F525",L"Fire",{
            {{.51,.97},{.30,.93},{.16,.78},{.14,.61},{.29,.35},{.32,.53},{.50,.30},{.51,.04},{.70,.23},
             {.77,.45},{.82,.37},{.89,.59},{.86,.79},{.71,.93},{.51,.97}},
            {{.51,.97},{.40,.82},{.45,.66},{.54,.59},{.64,.74},{.61,.88},{.51,.97}}},.48},
        {"broken-heart",L"\U0001F494",L"Broken heart",{
            {{.46,.91},{.10,.55},{.04,.34},{.11,.17},{.27,.10},{.40,.14},{.48,.26},{.38,.45},{.54,.57},{.46,.91}},
            {{.54,.91},{.90,.55},{.96,.34},{.89,.17},{.73,.10},{.60,.14},{.54,.28},{.47,.42},{.63,.55},{.54,.91}}},.52},
        {"check",L"\u2705",L"Check",{{{.08,.51},{.37,.80},{.93,.20}}},.43},
        {"cross",L"\u274C",L"Cross",{{{.18,.18},{.82,.82}},{{.82,.18},{.18,.82}}},.42},
        {"question",L"\u2753",L"Question",{
            {{.18,.27},{.25,.12},{.42,.05},{.61,.05},{.78,.16},{.80,.33},{.68,.45},{.50,.54},{.48,.67}},
            {{.48,.86},{.48,.95}}},.43},
        {"exclamation",L"\u2757",L"Exclamation",{{{.50,.05},{.50,.70}},{{.50,.86},{.50,.95}}},.42},
        {"warning",L"\u26A0\uFE0F",L"Warning",{
            {{.50,.07},{.96,.91},{.04,.91},{.50,.07}},{{.50,.37},{.50,.62}},{{.50,.73},{.50,.80}}},.49},
        {"star",L"\u2B50",L"Star",{
            {{.50,.05},{.63,.36},{.96,.39},{.71,.61},{.79,.94},{.50,.76},{.21,.94},{.29,.61},{.04,.39},{.37,.36},{.50,.05}}},.48},
        {"lightning",L"\u26A1",L"Lightning",{
            {{.57,.04},{.18,.57},{.44,.57},{.35,.96},{.83,.40},{.55,.40},{.70,.04},{.57,.04}}},.45},
        {"hundred",L"\U0001F4AF",L"Hundred",{
            {{.04,.31},{.17,.16},{.17,.65}},
            {{.28,.25},{.35,.16},{.48,.16},{.54,.25},{.54,.57},{.47,.65},{.34,.65},{.28,.56},{.28,.25}},
            {{.64,.25},{.71,.16},{.84,.16},{.90,.25},{.90,.57},{.83,.65},{.70,.65},{.64,.56},{.64,.25}},
            {{.04,.76},{.95,.72}},{{.09,.90},{.88,.85}}},.55},
        {"zzz",L"\U0001F4A4",L"Zzz",{
            {{.55,.08},{.95,.08},{.55,.45},{.95,.45}},
            {{.29,.40},{.55,.40},{.29,.64},{.55,.64}},
            {{.04,.64},{.26,.64},{.04,.89},{.26,.89}}},.51},
    }};
    return catalog;
}
int emojiIndex(std::string_view id) {
    const auto& items=emojiCatalog();
    for (size_t i=0; i<items.size(); ++i)
        if (id==items[i].id) return static_cast<int>(i);
    return kNoEmoji;
}
const EmojiPins& defaultEmojiPins() {
    static const EmojiPins defaults{{"like","dislike","love","haha","sad","angry"}};
    return defaults;
}
EmojiPins normalizeEmojiPins(const EmojiPins& saved) {
    EmojiPins out;
    std::array<bool,kEmojiCount> used{};
    for (size_t i=0; i<out.size(); ++i) {
        const int id=emojiIndex(saved[i]=="smirk" ? "bullseye" : saved[i]);
        if (id>=0 && !used[static_cast<size_t>(id)]) {
            out[i]=emojiCatalog()[static_cast<size_t>(id)].id;
            used[static_cast<size_t>(id)]=true;
        }
    }
    for (size_t i=0; i<out.size(); ++i) {
        if (!out[i].empty()) continue;
        int fallback=emojiIndex(defaultEmojiPins()[i]);
        if (used[static_cast<size_t>(fallback)]) {
            fallback=0;
            while (used[static_cast<size_t>(fallback)]) ++fallback;
        }
        out[i]=emojiCatalog()[static_cast<size_t>(fallback)].id;
        used[static_cast<size_t>(fallback)]=true;
    }
    return out;
}
bool replaceEmojiPin(EmojiPins& pins, size_t slot, int emoji) {
    if (slot>=pins.size() || emoji<0 || emoji>=kEmojiCount) return false;
    pins=normalizeEmojiPins(pins);
    const auto* id=emojiCatalog()[static_cast<size_t>(emoji)].id;
    if (pins[slot]==id) return false;
    const auto other=std::find(pins.begin(),pins.end(),id);
    if (other!=pins.end()) std::swap(pins[slot],*other);
    else pins[slot]=id;
    return true;
}
DrawingPlan planEmoji(int emoji, const ScreenRect& r) {
    DrawingPlan plan;
    plan.targetRect=r;
    if (emoji<0 || emoji>=kEmojiCount || !r.isValid(36)) return plan;
    const auto& item=emojiCatalog()[static_cast<size_t>(emoji)];
    double left=1e6, top=1e6, right=-1e6, bottom=-1e6;
    for (const auto& s : item.paths) for (const auto& p : s) {
        left=std::min(left,p.x); right=std::max(right,p.x);
        top=std::min(top,p.y); bottom=std::max(bottom,p.y);
    }
    const double wid=right-left, h=bottom-top;
    const double side=std::min(r.width(),r.height());
    const double pad=std::max(3.0,side*.09);
    const double longSide=std::min(125.0,side*item.fill);
    const double scale=std::min({longSide/std::max(wid,h),
        wid>0.0?(r.width()-2*pad)/wid:1e6,h>0.0?(r.height()-2*pad)/h:1e6});
    const double cx=r.left+r.width()*.5, cy=r.top+r.height()*.5;
    plan.glyphHeightPx=h*scale;
    plan.glyphWidthScalePx=wid*scale;
    for (const auto& s : item.paths) {
        Stroke out;
        for (const auto& p : s) {
            const Vec2 q{cx + (p.x-(left+right)*.5)*scale,cy + (p.y-(top+bottom)*.5)*scale};
            if (out.empty() || !samePixel(out.back(),q)) out.push_back(q);
        }
        if (out.size()<2) continue;
        for (size_t i=1; i<out.size(); ++i) plan.totalInkPx+=distance(out[i-1],out[i]);
        if (!plan.strokes.empty()) plan.totalTravelPx+=distance(plan.strokes.back().back(),out.front());
        plan.strokes.push_back(std::move(out));
    }
    // Empty lines/letter tags are the existing engine's neutral geometry case.
    // Dimensions remain real geometry measurements, not a synthetic glyph.
    return plan;
}

} // namespace md
