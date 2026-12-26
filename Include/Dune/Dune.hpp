#pragma once

#include <Dune/Core.hpp>
#include <Dune/Window.hpp>

#if defined(DUNE_AUDIO) && DUNE_AUDIO
#include <Dune/Audio.hpp>
#endif
#if defined(DUNE_DATA_FORMATS) && DUNE_DATA_FORMATS
#include <Dune/DataFormats.hpp>
#endif
#if defined(DUNE_GUI) && DUNE_GUI
#include <Dune/GUI.hpp>
#endif
#if defined(DUNE_MATH) && DUNE_MATH
#include <Dune/Math.hpp>
#endif
#if defined(DUNE_RENDERER) && DUNE_RENDERER
#include <Dune/Renderer.hpp>
#endif
