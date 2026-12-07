// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "gui/gpu_info.h"

#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLFunctions>

namespace vecosim::gui {

namespace {

QString GlString(QOpenGLFunctions* functions, const GLenum name) {
    const auto* value = functions->glGetString(name);
    return value != nullptr ? QString::fromLatin1(reinterpret_cast<const char*>(value)) : QStringLiteral("unknown");
}

}  // namespace

QString QueryGpuDescription() {
    QOffscreenSurface surface;
    surface.create();
    QOpenGLContext context;
    if (!context.create() || !context.makeCurrent(&surface)) {
        return QStringLiteral("unknown");
    }
    QOpenGLFunctions* functions = context.functions();
    const QString description = QStringLiteral("%1 (OpenGL %2)").arg(GlString(functions, GL_RENDERER), GlString(functions, GL_VERSION));
    context.doneCurrent();
    return description;
}

}  // namespace vecosim::gui
