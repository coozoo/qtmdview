#pragma once

#include <QOpenGLWidget>

#include <functional>
#include <utility>

// A widget drawn by OpenGL, by the function given, whole each time (OpenGL keeps nothing between
// two drawings). For what moves with a scroll: drawn into the window's image, it went to the
// screen with every step, and the whole image with it (on Android copied and uploaded as a texture
// each time); while only such widgets change, Qt puts their textures on the screen and nothing else.
//
// As a scroll area's viewport, the area's background fill must be turned off after setViewport():
// on an OpenGL widget it is a clear to the window's colour at every QPainter::begin()
class GlSurface : public QOpenGLWidget
{
public:
    explicit GlSurface(std::function<void()> paint, QWidget *parent = nullptr)
        : QOpenGLWidget(parent)
        , m_paint(std::move(paint))
    {
    }

    // QTMDVIEW_RASTER=1 keeps the window's image, to compare
    static bool enabled() { return !qEnvironmentVariableIsSet("QTMDVIEW_RASTER"); }

protected:
    void paintGL() override { m_paint(); }

private:
    std::function<void()> m_paint;
};
