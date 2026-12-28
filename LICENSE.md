# Licensing and reuse

Radio To Drone was created by [Matias Brunacci](https://www.matiasbrunacci.com/). Read the notices in each source file or component for its license.

- MPL-covered files, including changes to FM1 Field and fm1-base, use [MPL 2.0](LICENSE). The source in `app/` and `base/` is the corresponding firmware source. The upstream [licensing record](FM1-FIELD-LICENSING.md), [provenance](PROVENANCE.md) and [notices](LICENSES/) cover the other included components.
- Update loader and BSP files follow their individual notices. See the [BSP notice](base/bsp/NOTICE) and [BSP licenses](base/bsp/LICENSES/).
- [AMB-1 plate reverb](app/rtd_plate.h) is MPL 2.0. [ECHOFIELD delay](app/rtd_ef_echo.h) retains its MIT notice. Earlier versions included Drive and Lo-Fi from Felucca Engines under MIT.
- Radio To Drone’s [Stretch engine](app/rtd_stretch.h) and [automatic quality controller](app/rtd_stretch_auto.h) are licensed under MPL 2.0. The algorithm is inspired by [PaulStretch by Nasca Octavian Paul](https://github.com/paulnasca/paulstretch_cpp).
- The [boot logo letters](app/rtd_logo.h) are rasterized from DejaVu Sans Mono Bold, under the [Bitstream Vera and DejaVu license](https://dejavu-fonts.github.io/License.html).
- The original editorial text and project artwork are © Matias Brunacci. Any file or material identified as separately reserved follows the [firmware use terms](FIRMWARE-USE-TERMS.md) where applicable. Third-party material follows its own notices.

Apply the same permissions when using a coding assistant. For material reserved by Matias Brunacci, ask before copying it into another product or publishing a derivative. The underlying ideas and control behavior can be used as reference for your own implementation, subject to applicable law.
