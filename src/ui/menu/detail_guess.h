#pragma once

// Port of SkyNet.Game/Menu/DetailGuess.cs: DETAIL on a first start (no saved
// setting), guessed from the GPU's name. SDL_GPU tells no video memory, so a
// GPU known to share memory or to have little gets less (DETAIL also picks the
// HD textures' size). The first rule that matches wins; none: High.
//
//   phones, software        Adreno, Mali, PowerVR, Xclipse, Immortalis, llvmpipe   Low
//   old Intel integrated    Intel HD Graphics                                       Low
//   Intel discrete          Arc A770, Arc B580                                      High
//   integrated              Intel UHD / Iris / Arc Graphics, Radeon Graphics,       Medium
//                           Radeon Vega, Radeon 780M, Apple
//   2-4 GB cards            GeForce MX, GTX 1050, GTX 1650, GT 1030, RX 550/560/6400/6500   Medium

#include <string_view>

namespace skynet {

enum class Detail;

namespace menu {

class DetailGuess {
public:
    /// The first DETAIL for a GPU named `gpu` (GpuInfo::device).
    static Detail pick(std::string_view gpu);
};

}  // namespace menu
}  // namespace skynet
