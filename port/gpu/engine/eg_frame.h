/*
 * What a picture of the new renderer is made of, between the files of port/gpu/engine: the GS registers as the stream sets them
 * (eg_regs.cpp), the assets (eg_mesh.cpp, eg_image.cpp), and the list of draws in the game's order (eg_scene.cpp draws it).
 */
#ifndef XSG_EG_FRAME_H
#define XSG_EG_FRAME_H

#include <cstdint>
#include <memory>
#include <vector>

#include "../../runtime/eg_ipc.h"
#include "eg_program.h"
#include "image.hpp"

namespace eg {

// (in 64 bits: FRAME.FBMSK is 32 wide, and 1u << 32 is undefined; clang on arm64 made it a mask that drew nothing)
inline uint32_t Bits(uint64_t v, uint32_t at, uint32_t n) { return uint32_t((v >> at) & ((1ull << n) - 1)); }

/* The GS registers a draw goes by, those of one context */
struct State {
    uint64_t tex0, clamp, tex1, alpha, test, frame, zbuf, scissor, xyoffset, texa, fogcol, fba;
    uint32_t prim;
};

/* The registers by their A+D address, followed through the GIF data of all paths (one parser for each). */
struct Regs {
    uint64_t r[128] = {};
    void Set(uint32_t address, uint64_t v) { r[address & 127] = v; }
    /* An A+D packet as VU1 kicks it: a GIF tag, then its pairs */
    void Packet(const uint64_t* q, uint32_t quadwords);
    State Of(uint32_t prim) const;
};
/* Who hears of what is more than a register: the prims and the transfers (eg_prim.cpp). */
struct Sink {
    virtual void Prim() = 0;                                            /* PRIM was written: another strip begins */
    virtual void Changed() = 0;                                         /* a register a draw goes by */
    virtual void Kick(uint32_t address, uint64_t xyz, bool draw) = 0;   /* a vertex, as XYZF2 (4) or XYZ2 (5) hold it */
    virtual void Transfer() = 0;                                        /* TRXDIR */
    virtual void Texels(const uint8_t* data, uint32_t len) = 0;
};
/* GIF data into the registers; sink null: nobody hears of its prims. */
struct GifParser {
    uint32_t left = 0, nreg = 0, at = 0, flg = 0, count = 0, q = 0x3f800000;    /* q: a packed ST's, which the next packed RGBA takes */
    uint64_t regs = 0;
    void Feed(Regs& regs, const uint8_t* data, uint32_t len, Sink* sink);
};

/* A block's geometry, made once from its VIF codes. */
struct Vertex {             /* one layout for all programs */
    float p[4];             /* xyz, w = S */
    float n[4];             /* normal, w = T */
    float c[4];             /* colour, 0x80 = 1.0 */
    uint32_t b[4];          /* bones (quadword addresses), kSkin; the normal's number and that of the batch, kStrip; kLit: w holds the facing normal */
    float w[4];             /* weights; strips: a normal we made (the game has none) */
};
struct MeshRun {            /* strips with one state */
    uint32_t first, n;      /* indices */
    int32_t change;         /* into Mesh::changes: registers and constants that are set before it, -1: none */
    uint32_t box, boxes;    /* its batches in Mesh::boxes */
};
struct MeshBox {            /* a batch: its triangles' indices, the box of its places (eg_scene.cpp Pieces) */
    uint32_t first, n;
    float lo[3], hi[3];
    /* kSkin: the bones its vertices name (quadwords from 732; those of the first two slots first: bones01 of them), 0xff: too many;
       the largest sum of their weights as group 0 and as groups 2 and 3 read them (eg_part.vert Skin), not a number: one is below 0 */
    int16_t bone[8];
    uint8_t bones, bones01;
    float most[2];
};
struct MeshChange { uint64_t ad[3][2]; float q[4][4]; bool consts; };   /* ad[2] in place of ad[1] with another texture area */
struct MeshMorph { uint32_t vertex, n, keys, at; };     /* a batch whose places (and second stream) lie between keys */
struct Mesh {
    EgMesh head;
    std::vector<uint8_t> codes;                         /* until it is parsed */
    std::vector<Vertex> v;
    std::vector<uint32_t> index;
    std::vector<MeshRun> runs;
    std::vector<MeshBox> boxes;
    std::vector<MeshChange> changes;
    std::vector<MeshMorph> morphs;
    std::vector<float> keys;
    int layout = -1;
    bool glows = false;                                 /* a lamp, a screen: painted evenly at 120 or more (RENDER2_LIGHT.md L1) */
    bool metal = false;                                 /* the artists named it metal (eg_light_names.cpp NamedMetal) */
    uint8_t stuff = 0;                                  /* what a figure's is made of, by its names (eg_light.h Stuff) */
    uint32_t base_vertex = 0, base_index = 0;           /* in the buffers all meshes share (eg_scene.cpp Gather), */
    bool placed = false;                                /* once it has its place there */
    const char* Name() const { return reinterpret_cast<const char*>(head.block); }
    const char* Texture() const { return reinterpret_cast<const char*>(head.block) + 0x150; }
};
void ParseMesh(Mesh& m, int layout);
const Mesh* MeshOf(uint32_t id);                        /* null: none came with that number */

namespace surface { struct Picture; }                   /* eg_surface.h */
/* An image: the rectangle of texels a CLAMP names, of a set as the game uploads it. */
struct Image {
    Vulkan::ImageHandle img;
    int32_t x, y, w, h;     /* the rectangle, in texels of the TEX0 */
    bool over;              /* some alpha is above 0x80 (1.0) */
    bool flat;              /* one colour inside a border of one texel: a fill */
    std::shared_ptr<surface::Picture> pic;      /* what there is of it beside the plain one: mipmaps, enlarged */
    float mean[3] = {1, 1, 1};                  /* its colour by its alpha, all of it, 1.0 = white: what it gives off where it is added (eg_effect.cpp) */
};
struct Set { std::vector<uint8_t> bytes; };             /* EgSet and what follows it */
constexpr uint64_t kTexels = ~(7ull << 34 | 7ull << 61);        /* what of a TEX0 says which texels: not TCC, TFX, CLD */
std::shared_ptr<Image> GetImage(Vulkan::Device& dev, uint64_t set_id, const Set& set, const State& s);     /* made once, kept */
void Ahead(Vulkan::Device& dev, uint64_t set_id, const Set& set, const State& s);   /* made on a thread of its own until GetImage asks for it */
void ForgetImages(uint64_t set_id);
/* The card's memory is full (eg_room.cpp): the images no picture drew since this one (room::Picture) go; how many */
size_t LetGoImages(uint32_t before);
size_t ImagesKept();
/* All of the texture a TEX0 names, RGBA8 */
std::vector<uint32_t> Whole(uint64_t set_id, const Set& set, uint64_t tex0, uint32_t* w, uint32_t* h);
std::shared_ptr<Image> MakeImage(Vulkan::Device& dev, uint64_t set_id, const Set& set, const State& s);

/* A part as it arrived, with the registers of that moment. */
struct Part {
    EgPart p;
    uint32_t joint_at;      /* in Frame::joints, matrices */
    float down = 0;         /* metres its joints were set down by (eg_light.h SetDownBy) */
    int32_t source[2];      /* the buffer that TEX0 named when the part came (BufferImage), -1: none; [1]: for the second strip of variant 3 */
    std::shared_ptr<Image> made;    /* a light's texture the game uploaded anew, as it lay when the part came (eg_scene.cpp Uploaded) */
    Regs regs;
};
/* Prims out of the packets with one state, as triangles, or a copy from one buffer into another (eg_prim.cpp) */
struct PrimVertex { float x, y, z, fog, s, t, q; uint32_t rgba; };      /* pixels of the buffer; z / 2^24 */
struct Prim {
    State s;
    uint32_t first, n;                  /* in Frame::prim_vertices */
    int32_t target, source;             /* buffers (eg_prim.h); source: the one that is the texture, or that is copied; -1: none */
    std::shared_ptr<Image> image;
    uint8_t low;                        /* sprites: 1 for x, 2 for y: the texture goes 1:1 with pixels it is not aligned to */
    int8_t bit;                         /* the top bit of the alpha it writes: 0, 1, -1: not one for all */
    bool copy, own, over, wide, full;   /* own: reads each pixel's own place; over: alpha may pass 0x80; wide, full: sprites over the whole width, picture */
    bool fill;                          /* textured triangles over all of 4:3 and past it */
    int32_t rect[6];                    /* copy: x, y from and to, w, h */
};
/* The buffers a picture reads before it has drawn them, as they were when it was drawn first (eg_prim.cpp) */
struct Before { bool drawn = false; std::vector<std::pair<int32_t, Vulkan::ImageHandle>> kept; };
/* One picture's draws, in the game's order.  It is drawn once when it comes, which carries the buffers on; it, and copies of it with parts
   moved, can be drawn again later without a trace. */
struct Item { enum Kind : uint32_t { kPart, kPrim } kind; uint32_t index; };
struct Frame {
    uint32_t vsync = 0;
    std::vector<Item> items;
    std::vector<Part> parts;
    std::vector<float> joints;
    std::vector<EgCamera> cams;         /* 64, by EgPart::camera: those the matrices were made with */
    std::vector<Prim> prims;
    std::vector<PrimVertex> prim_vertices;
    uint32_t unnamed = 0;               /* textures nobody can say the origin of: those draws are left out */
    uint32_t large = 0;                 /* ... that cover a good part of the picture: the last one stays a moment (Complete) */
    uint32_t show = 0;                  /* framed at this width in the GS's pixels, black beside it; 0: all of it (EgStep.show) */
    uint32_t shape = 0;                 /* the whole picture drawn at this width in the GS's pixels, a cutscene's; 0: the window's (EgStep.shape) */
    uint8_t field = 0;                  /* a field room by the game's camera; 2: whose set ends beside 4:3 (EgStep.field) */
    uint8_t cutscene = 0;               /* 1: a cutscene (EgStep.scene) */
    std::shared_ptr<Before> before = std::make_shared<Before>();
    void Clear() { items.clear(), parts.clear(), joints.clear(), cams.clear(), prims.clear(), prim_vertices.clear(), unnamed = large = show = shape = 0, field = cutscene = 0, before = std::make_shared<Before>(); }
};
/* An empty frame, with the room of one that went (eg_frames.cpp) */
Frame TakeFrame();

}  // namespace eg

#endif
