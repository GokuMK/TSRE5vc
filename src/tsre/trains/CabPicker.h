#pragma once
#include <QString>
#include <functional>
#include <memory>
#include <vector>

class CabView;
struct CabParts;
class SFileComplex;

// A 3D cab's interactive parts for the mouse (task driving 08): the parts
// of the controls the mouse works (levers and switches), their triangles
// read from a copy of the cab's shape made for this (the drawn shape keeps
// none on the CPU), a bounding sphere each. A ray is tested against them,
// the spheres first, the nearest triangle met kept. Made once, not changed.
class CabPicker {
  public:
    struct Part {
        // The shape's part (its matrix) and its control in the .cvf.
        int part = -1;
        int control = -1;
        // A display's key on its own (task maszyna 08: the cab's .sd names
        // it `<display>.<key>` and no control uses it; MaSzyna's screen
        // buttons without an .mmd entry): picked as a control is, never as
        // a screen.
        bool key = false;
        // Its triangles in its own space, three points each (x y z), and
        // their texture coordinates (u v).
        std::vector<float> points;
        std::vector<float> uvs;
        float center[3] = {0.0f, 0.0f, 0.0f};
        float radius = 0.0f;
    };
    struct Hit {
        // -1: nothing met.
        int control = -1;
        int part = -1;
        // How far along the ray, in its direction's lengths; the point met,
        // in the ray's space; its texture coordinates.
        float distance = 0.0f;
        float point[3] = {0.0f, 0.0f, 0.0f};
        float uv[2] = {0.0f, 0.0f};
        // The triangle met, in the ray's space, and its corners' texture
        // coordinates (a replaced texture's face: task scripting 10).
        float corners[9] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
        float cornerUvs[6] = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f};
    };

    // The controls the mouse works: levers and switches (Open Rails' discrete
    // controls, not its displays).
    static bool interactive(const QString &kind);
    // From the cab's shape, read on the CPU. A control's lit overlays (its
    // parts all in bright light materials, as the cab light's over the
    // dials) are left out where it has other parts.
    // `keyParts`: parts taken as display keys of their own (Part::key).
    static std::shared_ptr<const CabPicker> make(const SFileComplex &shape, const CabView &view, const CabParts &parts,
                                                 const std::vector<int> &keyParts = {});
    // The shape read again from its file and its picker made, on a worker:
    // the shape comes back, to be let go on the main thread (its destructor
    // uses the shape loader's state, the main thread's). No picker when the
    // shape cannot be read.
    struct Loaded {
        std::shared_ptr<const CabPicker> picker;
        std::shared_ptr<SFileComplex> shape;
    };
    static Loaded load(const QString &shapePath, const CabView &view, const CabParts &parts,
                       const std::vector<int> &keyParts = {});
    // An empty one, parts added by hand (tests).
    CabPicker() = default;
    void add(Part part);

    // The nearest interactive part the ray (origin, direction) meets, each
    // part placed by `place`: its space to the ray's, a column-major matrix
    // (false: left out, as a part not drawn); only those `accept` takes,
    // where given (a display's screen parts, passing over the controls lying
    // on them), else only the controls' (a screen's parts passed over).
    Hit pick(const float *origin, const float *direction,
             const std::function<bool(int part, float *matrix)> &place,
             const std::function<bool(const Part &part)> &accept = {}) const;
    const std::vector<Part> &parts() const { return list; }

  private:
    std::vector<Part> list;
};
