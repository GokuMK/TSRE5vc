/*  This file is part of TSRE5.
 *
 *  TSRE5 - train sim game engine and MSTS/OR Editors.
 *  Copyright (C) 2016 Piotr Gadecki <pgadecki@gmail.com>
 *
 *  Licensed under GNU General Public License 3.0 or later.
 *
 *  See LICENSE.md or https://www.gnu.org/licenses/gpl.html
 */

#include <tsre/renderer/GlUiDrawer.h>
#include <tsre/renderer/UiDrawList.h>
#include <tsre/renderer/UiProjection.h>

#include <QDebug>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QOpenGLShaderProgram>

namespace {

const char *VertexShader = R"(#version 330 core
layout(location = 0) in vec2 position;
layout(location = 1) in vec4 colour;
layout(location = 2) in vec2 uv;
uniform mat4 transform;
uniform vec2 translation;
out vec4 vColour;
out vec2 vUv;
void main() {
    vColour = colour;
    vUv = uv;
    gl_Position = transform * vec4(position + translation, 0.0, 1.0);
}
)";

const char *FragmentShader = R"(#version 330 core
in vec4 vColour;
in vec2 vUv;
uniform sampler2D image;
// 1 for straight alpha textures (TexLib's).
uniform float premultiply;
// A gradient (task scripting 15, UiDrawList::Gradient): 0 none, 1 linear,
// 2 radial, 3 conic; vUv the element's own pixels.
uniform int gradient;
uniform int repeating;
uniform vec2 gradientP;
uniform vec2 gradientV;
uniform int stops;
uniform vec4 stopColours[16];
uniform float stopPositions[16];
out vec4 fragColor;
const float PI = 3.14159265;
// Between two stops eased as RmlUi's backend; two at one place a step.
vec4 stopColour(float t) {
    vec4 colour = stopColours[0];
    for (int i = 1; i < stops; ++i) {
        float a = stopPositions[i - 1], b = stopPositions[i];
        colour = mix(colour, stopColours[i], b > a ? smoothstep(a, b, t) : step(b, t));
    }
    return colour;
}
void main() {
    if (gradient == 0) {
        vec4 texel = texture(image, vUv);
        texel.rgb *= mix(1.0, texel.a, premultiply);
        fragColor = vColour * texel;
        return;
    }
    vec2 d = vUv - gradientP;
    float t;
    if (gradient == 1) {
        t = dot(gradientV, d) / max(dot(gradientV, gradientV), 1e-12);
    } else if (gradient == 2) {
        t = length(gradientV * d);
    } else {
        mat2 r = mat2(gradientV.x, -gradientV.y, gradientV.y, gradientV.x);
        vec2 v = r * d;
        t = 0.5 + atan(-v.x, v.y) / (2.0 * PI);
    }
    float t0 = stopPositions[0], t1 = stopPositions[stops - 1];
    if (repeating != 0 && t1 > t0)
        t = t0 + mod(t - t0, t1 - t0);
    fragColor = vColour * stopColour(t);
}
)";

}

GlUiDrawer::~GlUiDrawer() {
    release();
}

void GlUiDrawer::release() {
    QOpenGLContext *current = QOpenGLContext::currentContext();
    if (current != nullptr && current == context) {
        QOpenGLExtraFunctions *f = current->extraFunctions();
        for (auto &entry : geometries) {
            f->glDeleteVertexArrays(1, &entry.second.array);
            f->glDeleteBuffers(1, &entry.second.vertices);
            f->glDeleteBuffers(1, &entry.second.indices);
        }
        for (auto &entry : textures)
            f->glDeleteTextures(1, &entry.second);
        if (white != 0)
            f->glDeleteTextures(1, &white);
    }
    geometries.clear();
    textures.clear();
    white = 0;
    delete program;
    program = nullptr;
    context.clear();
}

bool GlUiDrawer::ensureProgram() {
    if (program != nullptr)
        return program->isLinked();
    context = QOpenGLContext::currentContext();
    program = new QOpenGLShaderProgram();
    program->addShaderFromSourceCode(QOpenGLShader::Vertex, VertexShader);
    program->addShaderFromSourceCode(QOpenGLShader::Fragment, FragmentShader);
    if (!program->link()) {
        qWarning().noquote() << "[ui] the OpenGL UI program:" << program->log();
        return false;
    }
    transformUniform = program->uniformLocation("transform");
    translationUniform = program->uniformLocation("translation");
    premultiplyUniform = program->uniformLocation("premultiply");
    gradientUniform = program->uniformLocation("gradient");
    repeatingUniform = program->uniformLocation("repeating");
    gradientPUniform = program->uniformLocation("gradientP");
    gradientVUniform = program->uniformLocation("gradientV");
    stopsUniform = program->uniformLocation("stops");
    stopColoursUniform = program->uniformLocation("stopColours");
    stopPositionsUniform = program->uniformLocation("stopPositions");
    program->bind();
    program->setUniformValue("image", 0);
    program->release();
    // Untextured draws sample white.
    QOpenGLExtraFunctions *f = context->extraFunctions();
    const quint8 pixel[4] = {255, 255, 255, 255};
    f->glGenTextures(1, &white);
    f->glBindTexture(GL_TEXTURE_2D, white);
    f->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixel);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    return true;
}

const GlUiDrawer::Geometry *GlUiDrawer::geometryFor(UiDrawList &list, quint64 id) {
    auto kept = geometries.find(id);
    if (kept != geometries.end())
        return &kept->second;
    auto source = list.geometries.find(id);
    if (source == list.geometries.end())
        return nullptr;
    QOpenGLExtraFunctions *f = context->extraFunctions();
    Geometry geometry;
    geometry.count = int(source->second.indices.size());
    f->glGenVertexArrays(1, &geometry.array);
    f->glBindVertexArray(geometry.array);
    f->glGenBuffers(1, &geometry.vertices);
    f->glBindBuffer(GL_ARRAY_BUFFER, geometry.vertices);
    f->glBufferData(GL_ARRAY_BUFFER, GLsizeiptr(source->second.vertices.size() * sizeof(UiDrawList::Vertex)),
                    source->second.vertices.data(), GL_STATIC_DRAW);
    f->glGenBuffers(1, &geometry.indices);
    f->glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, geometry.indices);
    f->glBufferData(GL_ELEMENT_ARRAY_BUFFER, GLsizeiptr(source->second.indices.size() * sizeof(quint32)),
                    source->second.indices.data(), GL_STATIC_DRAW);
    const GLsizei stride = sizeof(UiDrawList::Vertex);
    f->glEnableVertexAttribArray(0);
    f->glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(0));
    f->glEnableVertexAttribArray(1);
    f->glVertexAttribPointer(1, 4, GL_UNSIGNED_BYTE, GL_TRUE, stride, reinterpret_cast<void *>(8));
    f->glEnableVertexAttribArray(2);
    f->glVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, stride, reinterpret_cast<void *>(12));
    f->glBindVertexArray(0);
    return &(geometries[id] = geometry);
}

bool GlUiDrawer::boundStencil(QOpenGLExtraFunctions *f) {
    GLint framebuffer = 0;
    f->glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &framebuffer);
    const GLenum attachment = framebuffer == 0 ? GL_STENCIL : GL_STENCIL_ATTACHMENT;
    GLint type = GL_NONE, bits = 0;
    f->glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, attachment,
                                             GL_FRAMEBUFFER_ATTACHMENT_OBJECT_TYPE, &type);
    if (type == GL_NONE)
        return false;
    f->glGetFramebufferAttachmentParameteriv(GL_DRAW_FRAMEBUFFER, attachment,
                                             GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE, &bits);
    return bits > 0;
}

unsigned int GlUiDrawer::textureFor(UiDrawList &list, quint64 id) {
    if (id == 0)
        return white;
    auto kept = textures.find(id);
    if (kept != textures.end())
        return kept->second;
    auto source = list.textures.find(id);
    if (source == list.textures.end())
        return white;
    const QImage &image = source->second;
    QOpenGLExtraFunctions *f = context->extraFunctions();
    unsigned int texture = 0;
    f->glGenTextures(1, &texture);
    f->glBindTexture(GL_TEXTURE_2D, texture);
    f->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
    // The first row at v = 0, as RmlUi's texture coordinates count from the
    // top.
    f->glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, image.width(), image.height(), 0, GL_RGBA, GL_UNSIGNED_BYTE,
                    image.constBits());
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    f->glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    textures[id] = texture;
    return texture;
}

void GlUiDrawer::freeReleased(UiDrawList &list) {
    QOpenGLExtraFunctions *f = context->extraFunctions();
    for (quint64 id : list.releasedGeometries) {
        auto kept = geometries.find(id);
        if (kept == geometries.end())
            continue;
        f->glDeleteVertexArrays(1, &kept->second.array);
        f->glDeleteBuffers(1, &kept->second.vertices);
        f->glDeleteBuffers(1, &kept->second.indices);
        geometries.erase(kept);
    }
    for (quint64 id : list.releasedTextures) {
        auto kept = textures.find(id);
        if (kept == textures.end())
            continue;
        f->glDeleteTextures(1, &kept->second);
        textures.erase(kept);
    }
    list.releasedGeometries.clear();
    list.releasedTextures.clear();
}

void GlUiDrawer::draw(UiDrawList &list, const LibraryTexture &library, bool topRowFirst) {
    QOpenGLContext *current = QOpenGLContext::currentContext();
    if (current == nullptr || list.width < 1 || list.height < 1)
        return;
    if (context != nullptr && context != current)
        release();
    if (!ensureProgram())
        return;
    freeReleased(list);
    if (list.draws.empty())
        return;

    QOpenGLExtraFunctions *f = current->extraFunctions();
    GLint viewport[4];
    f->glGetIntegerv(GL_VIEWPORT, viewport);
    GLint blendFunction[4];
    f->glGetIntegerv(GL_BLEND_SRC_RGB, &blendFunction[0]);
    f->glGetIntegerv(GL_BLEND_DST_RGB, &blendFunction[1]);
    f->glGetIntegerv(GL_BLEND_SRC_ALPHA, &blendFunction[2]);
    f->glGetIntegerv(GL_BLEND_DST_ALPHA, &blendFunction[3]);
    const GLboolean depthTest = f->glIsEnabled(GL_DEPTH_TEST);
    const GLboolean blend = f->glIsEnabled(GL_BLEND);
    const GLboolean cull = f->glIsEnabled(GL_CULL_FACE);
    const GLboolean scissor = f->glIsEnabled(GL_SCISSOR_TEST);
    // Clip masks (task scripting 12) in the bound framebuffer's stencil,
    // cleared first; without one they are left out (drawn unclipped).
    const bool masks = list.clipMasks && boundStencil(f);
    if (list.clipMasks && !masks && !unstencilledLogged) {
        unstencilledLogged = true;
        qWarning().noquote() << "[ui] a document's clip masks left out: its framebuffer has no stencil";
    }
    GLint stencilState[8] = {0, 0, 0, 0, 0, 0, 0, 0};
    const GLboolean stencilTest = f->glIsEnabled(GL_STENCIL_TEST);
    if (masks) {
        f->glGetIntegerv(GL_STENCIL_FUNC, &stencilState[0]);
        f->glGetIntegerv(GL_STENCIL_REF, &stencilState[1]);
        f->glGetIntegerv(GL_STENCIL_VALUE_MASK, &stencilState[2]);
        f->glGetIntegerv(GL_STENCIL_FAIL, &stencilState[3]);
        f->glGetIntegerv(GL_STENCIL_PASS_DEPTH_FAIL, &stencilState[4]);
        f->glGetIntegerv(GL_STENCIL_PASS_DEPTH_PASS, &stencilState[5]);
        f->glGetIntegerv(GL_STENCIL_WRITEMASK, &stencilState[6]);
        f->glGetIntegerv(GL_STENCIL_CLEAR_VALUE, &stencilState[7]);
        f->glClearStencil(0);
    }
    // The stencil cleared to 0, the whole framebuffer.
    const auto clearStencil = [f]() {
        f->glDisable(GL_SCISSOR_TEST);
        f->glStencilMask(0xFF);
        f->glClear(GL_STENCIL_BUFFER_BIT);
    };
    if (masks)
        clearStencil();

    f->glViewport(0, 0, list.width, list.height);
    f->glDisable(GL_DEPTH_TEST);
    f->glDisable(GL_CULL_FACE);
    f->glEnable(GL_BLEND);
    f->glBlendFuncSeparate(GL_ONE, GL_ONE_MINUS_SRC_ALPHA, GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
    f->glActiveTexture(GL_TEXTURE0);
    program->bind();
    // No gradient until a draw has one (the program keeps its uniforms).
    program->setUniformValue(gradientUniform, 0);
    gradientSet = 0;

    float projection[16];
    UiProjection::pixels(projection, list.width, list.height);
    if (topRowFirst) {
        projection[5] = -projection[5];
        projection[13] = -projection[13];
    }
    for (const UiDrawList::Draw &draw : list.draws) {
        if (draw.mask != UiDrawList::Draw::None && !masks)
            continue;
        const Geometry *geometry = geometryFor(list, draw.geometry);
        if (geometry == nullptr || geometry->count == 0)
            continue;
        // A mask (UiDrawList::Draw::Mask): Set writes its value under the
        // geometry; SetInverse its value over the whole framebuffer, then 0
        // under the geometry; Intersect adds 1 where the stencil holds the
        // mask before it. No colour. A draw clipped passes where the stencil
        // holds its mask's value.
        if (draw.mask != UiDrawList::Draw::None) {
            if (draw.clearStencil)
                clearStencil();
            if (draw.mask == UiDrawList::Draw::SetInverse) {
                f->glDisable(GL_SCISSOR_TEST);
                f->glClearStencil(draw.clipValue);
                f->glStencilMask(0xFF);
                f->glClear(GL_STENCIL_BUFFER_BIT);
                f->glClearStencil(0);
            }
            f->glEnable(GL_STENCIL_TEST);
            f->glColorMask(GL_FALSE, GL_FALSE, GL_FALSE, GL_FALSE);
            f->glStencilMask(0xFF);
            if (draw.mask == UiDrawList::Draw::Intersect) {
                f->glStencilFunc(GL_EQUAL, draw.clipValue, 0xFF);
                f->glStencilOp(GL_KEEP, GL_KEEP, GL_INCR);
            } else {
                f->glStencilFunc(GL_ALWAYS, draw.mask == UiDrawList::Draw::Set ? draw.clipValue : 0, 0xFF);
                f->glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);
            }
        } else if (masks && draw.clipped) {
            f->glEnable(GL_STENCIL_TEST);
            f->glStencilMask(0);
            f->glStencilFunc(GL_EQUAL, draw.clipValue, 0xFF);
            f->glStencilOp(GL_KEEP, GL_KEEP, GL_KEEP);
        } else if (masks) {
            f->glDisable(GL_STENCIL_TEST);
        }
        // A gradient (task scripting 15): its own uniforms, set as it changes;
        // white sampled.
        const UiDrawList::Gradient *gradient = nullptr;
        if (draw.gradient != 0) {
            const auto found = list.gradients.find(draw.gradient);
            if (found == list.gradients.end())
                continue;
            gradient = &found->second;
        }
        if (draw.gradient != gradientSet) {
            gradientSet = draw.gradient;
            program->setUniformValue(gradientUniform, gradient != nullptr ? gradient->function : 0);
            if (gradient != nullptr) {
                program->setUniformValue(repeatingUniform, gradient->repeating ? 1 : 0);
                program->setUniformValue(gradientPUniform, gradient->p[0], gradient->p[1]);
                program->setUniformValue(gradientVUniform, gradient->v[0], gradient->v[1]);
                program->setUniformValue(stopsUniform, gradient->stops);
                program->setUniformValueArray(stopColoursUniform, &gradient->colours[0][0],
                                              UiDrawList::Gradient::MaxStops, 4);
                program->setUniformValueArray(stopPositionsUniform, gradient->positions,
                                              UiDrawList::Gradient::MaxStops, 1);
            }
        }
        // A TexLib texture: drawn once loaded, its alpha straight.
        unsigned int texture = 0;
        const auto fromLibrary = list.libraryTextures.find(draw.texture);
        // A renderer's texture object (a view's): the OpenGL texture itself.
        const auto object = list.objectTextures.find(draw.texture);
        if (draw.mask != UiDrawList::Draw::None || gradient != nullptr) {
            texture = textureFor(list, 0);
        } else if (fromLibrary != list.libraryTextures.end()) {
            if (!library || !library(fromLibrary->second, texture))
                continue;
        } else if (object != list.objectTextures.end()) {
            texture = object->second;
            if (texture == 0)
                continue;
        } else {
            texture = textureFor(list, draw.texture);
        }
        if (draw.scissor) {
            f->glEnable(GL_SCISSOR_TEST);
            // From the bottom left.
            f->glScissor(draw.scissorRect[0],
                         topRowFirst ? draw.scissorRect[1]
                                     : list.height - draw.scissorRect[1] - draw.scissorRect[3],
                         draw.scissorRect[2], draw.scissorRect[3]);
        } else {
            f->glDisable(GL_SCISSOR_TEST);
        }
        float transform[16];
        UiProjection::multiply(transform, projection, draw.transformed ? draw.transform : nullptr);
        program->setUniformValue(transformUniform, *reinterpret_cast<const float(*)[4][4]>(transform));
        program->setUniformValue(translationUniform, draw.translation[0], draw.translation[1]);
        program->setUniformValue(premultiplyUniform, fromLibrary != list.libraryTextures.end() ? 1.0f : 0.0f);
        f->glBindTexture(GL_TEXTURE_2D, texture);
        f->glBindVertexArray(geometry->array);
        f->glDrawElements(GL_TRIANGLES, geometry->count, GL_UNSIGNED_INT, nullptr);
        if (draw.mask != UiDrawList::Draw::None)
            f->glColorMask(GL_TRUE, GL_TRUE, GL_TRUE, GL_TRUE);
    }
    if (masks) {
        if (stencilTest)
            f->glEnable(GL_STENCIL_TEST);
        else
            f->glDisable(GL_STENCIL_TEST);
        f->glStencilFunc(GLenum(stencilState[0]), stencilState[1], GLuint(stencilState[2]));
        f->glStencilOp(GLenum(stencilState[3]), GLenum(stencilState[4]), GLenum(stencilState[5]));
        f->glStencilMask(GLuint(stencilState[6]));
        f->glClearStencil(stencilState[7]);
    }
    f->glBindVertexArray(0);
    f->glBindTexture(GL_TEXTURE_2D, 0);
    program->release();

    f->glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
    f->glBlendFuncSeparate(GLenum(blendFunction[0]), GLenum(blendFunction[1]), GLenum(blendFunction[2]),
                           GLenum(blendFunction[3]));
    if (depthTest)
        f->glEnable(GL_DEPTH_TEST);
    if (!blend)
        f->glDisable(GL_BLEND);
    if (cull)
        f->glEnable(GL_CULL_FACE);
    if (scissor)
        f->glEnable(GL_SCISSOR_TEST);
    else
        f->glDisable(GL_SCISSOR_TEST);
}
