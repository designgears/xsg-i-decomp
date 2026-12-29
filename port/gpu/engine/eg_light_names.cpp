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

/* By the words in a figure's names, the block's first: kami: hair, kao: face, me, hitomi, matu, mayu, kuti, ha: eye, iris, lashes, brows, mouth, teeth (all lie in the face), hada: skin, te: hand, yubi: finger, ude: arm, kubi: neck, mimi: ear, mune: chest, asi: leg; fuku, nuno: cloth, uwagi: jacket, sode: sleeve, eri: collar;
   kawa: leather, kutu: shoes, tebukuro: glove; yoroi: armour */
Stuff NamedStuff(const char* block, const char* texture) {
    static const struct { const char* word; Stuff is; } kWords[] = {
        {"hair", kHairStuff}, {"kami", kHairStuff}, {"me", kEyeStuff}, {"eye", kEyeStuff}, {"hitomi", kEyeStuff}, {"matu", kEyeStuff}, {"mayu", kEyeStuff}, {"kuti", kEyeStuff}, {"ha", kEyeStuff}, {"face", kFaceStuff}, {"kao", kFaceStuff}, {"hada", kSkinStuff}, {"skin", kSkinStuff}, {"te", kSkinStuff}, {"hand", kSkinStuff}, {"yubi", kSkinStuff},
        {"ude", kSkinStuff}, {"kubi", kSkinStuff}, {"mune", kSkinStuff}, {"asi", kSkinStuff}, {"neck", kSkinStuff}, {"mimi", kSkinStuff}, {"ear", kSkinStuff}, {"cloth", kClothStuff}, {"fuku", kClothStuff}, {"uwagi", kClothStuff}, {"sode", kClothStuff}, {"eri", kClothStuff}, {"nuno", kClothStuff}, {"coat", kClothStuff},
        {"skirt", kClothStuff}, {"suit", kClothStuff}, {"zubon", kClothStuff}, {"kawa", kLeatherStuff}, {"leather", kLeatherStuff}, {"kutu", kLeatherStuff}, {"kutsu", kLeatherStuff}, {"boots", kLeatherStuff},
        {"shoes", kLeatherStuff}, {"tebukuro", kLeatherStuff}, {"glove", kLeatherStuff}, {"belt", kLeatherStuff}, {"metal", kMetalStuff}, {"kinzoku", kMetalStuff}, {"tetsu", kMetalStuff}, {"yoroi", kMetalStuff},
        {"armor", kMetalStuff}, {"armour", kMetalStuff}, {"gun", kMetalStuff}};
    for (const char* name : {block, texture}) {                 /* (the teeth and the eyes share the face's picture) */
        char word[33];
        int n = 0;
        for (int i = 0; i <= 32; ++i) {
            const unsigned char c = i < 32 ? static_cast<unsigned char>(name[i]) : 0;
            if (std::isalpha(c)) { word[n++] = char(std::tolower(c)); continue; }
            word[n] = 0;
            if (n) for (const auto& w : kWords) if (!std::strcmp(word, w.word)) return w.is;
            n = 0;
            if (!c) break;
        }
    }
    for (const char* name : {texture, block})                   /* ... and inside a longer one: sideHair, uwagimae */
        for (const auto& w : kWords) if (std::strlen(w.word) >= 4 && Has(name, w.word)) return w.is;
    return kNoStuff;
}

}  // namespace eg
