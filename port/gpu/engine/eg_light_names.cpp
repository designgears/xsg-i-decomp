/*
 * What glows, by the names the game's artists gave their blocks and textures.  The game itself does not mark lamps and screens
 * (port/docs/spec/RENDER2_LIGHT.md L1): most are painted evenly and bright, which eg_mesh.cpp sees; this is for the others, and for the
 * ceilings and walls that are painted so as well.
 */
#include <cctype>
#include <cstring>
#include <initializer_list>

#include "eg_light.h"

namespace eg {
namespace {

bool Has(const char* name, const char* part, const char* but = nullptr) {
    char low[33] = {};
    for (int i = 0; i < 32 && name[i]; ++i) low[i] = char(std::tolower(static_cast<unsigned char>(name[i])));
    const char* const at = std::strstr(low, part);
    return at && !(but && !std::strncmp(at, but, std::strlen(but)));
}

}  // namespace

int NamedGlow(const char* block, const char* texture) {
    /* hikari: light, denki: electric lamp, honoo: flame, moni: monitor */
    static const struct { const char *part, *but; } kGlow[] = {{"light", "lightning"}, {"lamp", nullptr}, {"neon", nullptr}, {"moni", "monika"}, {"hikari", nullptr}, {"denki", nullptr},
                                                              {"screen", nullptr}, {"laser", nullptr}, {"honoo", nullptr}, {"_tv", nullptr}, {"warning", nullptr}};
    /* ten, tenjo: ceiling, kabe: wall, yuka: floor, hashira: pillar, kaidan: stairs, mizo: groove */
    static const char* const kPlain[] = {"tenjo", "kabe", "yuka", "hashira", "kaidan", "mizo", "rail", "pipe", "y_el_"};
    for (const char* name : {texture, block})
        for (const auto& g : kGlow) if (Has(name, g.part, g.but)) return 1;
    for (const char* p : kPlain) if (Has(texture, p)) return -1;
    return !std::strncmp(texture, "ten_", 4) ? -1 : 0;
}

/* metal, kinzoku: metal; tetsu: iron (RENDER2_SURFACE.md: the artists' word agrees with the shine flag in 73 % of the figures' materials) */
bool NamedMetal(const char* block, const char* texture) {
    for (const char* name : {texture, block})
        if (Has(name, "metal") || Has(name, "kinzoku") || Has(name, "tetsu")) return true;
    return false;
}

}  // namespace eg
