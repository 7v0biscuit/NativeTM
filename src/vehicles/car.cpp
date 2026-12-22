#include "car.h"

#include "vram.h"

namespace nativetm::vehicles {

// The file starts with the places of its six sections: handling, the car near,
// the car far away, its shadow, its texture, its sound bank.
//
// A model is: 8, where its drawing order starts, how many parts, faces and
// corners, three points to hang things from, the parts (24 bytes each), the
// faces (20 each) and the corners (8 each). A part gives its first face, how
// many, its first corner and how many, then the same again for how it looks
// once damaged, its middle on the car, and whether its corners are about it.
bool read_car(const std::vector<uint8_t>& file, Vehicle& out, std::string& err) {
    out = Vehicle{};
    const Bytes b{file};
    const size_t model = b.u32(4), image = b.u32(16);
    const size_t parts = b.u32(model + 8), faces = b.u32(model + 12), corners = b.u32(model + 16);
    if (b.u32(0) != 0x18 || !b.has(model, 44) || b.u32(model) != 8 || parts == 0 || parts > 256 || faces > 65535 ||
        corners > 65535 || !b.has(model + 44, parts * 24 + faces * 20 + corners * 8)) {
        err = "this isn't a Twisted Metal III car file";
        return false;
    }
    VideoMemory vram;
    const int w = b.u16(image + 4), h = b.u16(image + 6);
    if (b.has(image, 8) && w <= 1024 && h <= 512 && b.has(image + 8, size_t(w) * size_t(h) * 2)) {
        std::vector<uint16_t> pixels(size_t(w) * size_t(h));
        for (size_t i = 0; i < pixels.size(); ++i) pixels[i] = b.u16(image + 8 + i * 2);
        vram.put(b.u16(image), b.u16(image + 2), w, h, pixels);
    }
    const size_t first_face = model + 44 + parts * 24, first_corner = first_face + faces * 20;
    for (size_t p = 0; p < parts; ++p) {
        const size_t at = model + 44 + p * 24;
        const size_t face = b.u16(at), count = b.u16(at + 2), corner = b.u16(at + 4), used = b.u16(at + 6);
        if (face + count > faces || corner + used > corners) {
            err = "the car file is damaged";
            return false;
        }
        Part part;
        // The file has y down and z along the car.
        const auto turned = [&](size_t o) {
            return Vec3{float(b.s16(o)), float(b.s16(o + 4)), -float(b.s16(o + 2))};
        };
        // Wheels and turrets turn about their own middle; the rest is drawn in place.
        if (file[at + 22] == 1) part.place.t = turned(at + 16);
        for (size_t i = 0; i < used; ++i) part.vertices.push_back(turned(first_corner + (corner + i) * 8));
        for (size_t i = 0; i < count; ++i) {
            const size_t f = first_face + (face + i) * 20;
            const uint8_t command = file[f + 3];
            if ((command & 0x74) != 0x24) continue;  // left empty
            Face out_face;
            out_face.corners = command & 8 ? 4 : 3;
            out_face.one_sided = !(command & 0x80);
            bool ok = true;
            for (size_t k = 0; k < size_t(out_face.corners); ++k) {
                static constexpr size_t uv[4] = {4, 8, 12, 14};
                out_face.uv[k] = {float(file[f + uv[k]]), float(file[f + uv[k] + 1])};
                out_face.vertex[k] = file[f + 16 + k];
                out_face.colour[k] = {128, 128, 128};
                ok = ok && out_face.vertex[k] < used;
            }
            if (!ok) continue;
            out_face.texture = vram.texture(b.u16(f + 6), b.u16(f + 10), 0, out);
            part.faces.push_back(out_face);
        }
        if (!part.faces.empty()) out.parts.push_back(std::move(part));
    }
    if (out.parts.empty()) {
        err = "the car has no shapes in it";
        return false;
    }
    out.measure();
    out.find_wheels();
    return true;
}

}  // namespace nativetm::vehicles
