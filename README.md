# Rainbow Orca Slicer

<p align="center">
  <a href="https://github.com/AlphaStudioDE/Rainbow-Orca-Slicer/releases/download/v2.4.0-dev-prismflow.3/Rainbow-Orca-Slicer-2.4.0-dev-PrismFlow-3-Windows-x64.exe"><img src="docs/download/windows-x64.svg" width="268" alt="Download for Windows (x64 · EXE installer)"></a>&nbsp;
  <a href="https://github.com/AlphaStudioDE/Rainbow-Orca-Slicer/releases/download/v2.4.0-dev-prismflow.3/Rainbow-Orca-Slicer-2.4.0-dev-PrismFlow-3-Linux-x86_64.AppImage"><img src="docs/download/linux-x86_64.svg" width="268" alt="Download for Linux (x86_64 · AppImage)"></a>&nbsp;
  <br>
  <a href="https://github.com/AlphaStudioDE/Rainbow-Orca-Slicer/releases/download/v2.4.0-dev-prismflow.3/Rainbow-Orca-Slicer-2.4.0-dev-PrismFlow-3-macOS-arm64.zip"><img src="docs/download/macos-arm64.svg" width="268" alt="Download for macOS (Apple Silicon · arm64 ZIP)"></a>&nbsp;
  <a href="https://github.com/AlphaStudioDE/Rainbow-Orca-Slicer/releases/download/v2.4.0-dev-prismflow.3/Rainbow-Orca-Slicer-2.4.0-dev-PrismFlow-3-macOS-x86_64.zip"><img src="docs/download/macos-x86_64.svg" width="268" alt="Download for macOS (Intel · x86_64 ZIP)"></a>&nbsp;
  <br>
  <sub>2.4.0-dev · PrismFlow Preview 3 &nbsp;·&nbsp; <a href="https://github.com/AlphaStudioDE/Rainbow-Orca-Slicer/releases/tag/v2.4.0-dev-prismflow.3">Release notes &amp; SHA-256</a></sub>
</p>

> **[View our Snapmaker Innovation Fund Phase 2 entry — Rainbow Spectrum](https://forum.snapmaker.com/t/rainbow-spectrum-aka-full-spectrum-2-0-optical-color-blending-for-the-snapmaker-u1/44279/1)**

<p align="center">
  <img src="resources/images/rainbow16_splash_dark.png" alt="Rainbow Orca startup screen featuring a rainbow-colored orca" width="720">
</p>

An [OrcaSlicer](https://github.com/OrcaSlicer/OrcaSlicer) fork for the **Snapmaker U1**, featuring **Rainbow Spectrum** optical color blending, Rainbow16 filament-slot painting, SpiderVein supports, and a perforated wipe tower.

## Rainbow Spectrum (aka Full Spectrum 2.0)

I designed and implemented **Rainbow Spectrum** from scratch as a feature in **Rainbow Orca**. You pick a target color, and the slicer suggests how to get close to it using the filaments you already have.

A thin, translucent outer perimeter lets the color of the filament behind it show through. The visible shade depends on which filaments are placed behind the outer perimeter and how wide the outer extrusion line is. Rainbow Spectrum models this effect, evaluates combinations of available filaments and outer-perimeter widths, and shows the closest matches as predicted color swatches.

### Two ways to set the filament color

- **Use a published filament swatch.** Use the color of a matching swatch from FilamentColors.xyz as the starting point for a filament slot. [FilamentColors.xyz](https://filamentcolors.xyz/)
- **Measure your own filament.** In a SnapScreen build with **AS7341** support enabled, place a sample from your spool in front of the sensor and press **Sense**. SnapScreen illuminates the sample, reads the reflected light across several spectral bands, and converts those readings into an estimated RGB color. You can save that result as the slot color and sync it to Rainbow Orca. [AS7341 sensor specifications](https://look.ams-osram.com/m/24266a3e584de4db/original/AS7341-DS000504.pdf)

In both workflows, Rainbow Spectrum uses the slot color to estimate **Transmission Distance (TD)** from reference samples in FilamentColors.xyz. The optical model uses that estimate to predict how much the filament behind the outer perimeter will contribute to the visible shade.

Once you choose a recipe, you can paint it onto your model like a regular filament color. During slicing, Rainbow Orca turns the recipe into perimeters with the specified materials and widths.

![Painting tool with numbered physical filament slots and a separate Rainbow Spectrum recipe palette](docs/screenshots/03-physical-filaments-and-rainbow-spectrum-recipes.png)

*The painting tool shows 16 numbered physical filament slots alongside five Rainbow Spectrum color recipes. Each recipe can be selected as a paint color.*

![Test cube with painted color patches across three faces](docs/screenshots/04-painted-color-test-cube.png)

*A test cube carries color patches across three faces, with the Rainbow Spectrum recipes visible in the sidebar.*

![Sliced cube revealing filament paths behind three large painted dots](docs/screenshots/05-rainbow-spectrum-sliced-color-blending.png)

*This job uses all 16 filaments loaded across four Creality CFS units. The cutaway shows how Rainbow Spectrum arranges different filaments within the walls of three large painted dots to create their blended shades.*

## Additional Rainbow Orca features

### Model painting with up to 16 physical filaments

In Rainbow16 mode, each color you paint with corresponds to a real filament slot. The G-code identifies the required slot and which of the U1’s four physical toolheads will use it.

**THE LIMIT OF 16 APPLIES TO THE PHYSICAL FILAMENTS SUPPLIED BY THE AUTOMATIC FEEDERS. IT DOES NOT LIMIT RAINBOW SPECTRUM TO 16 COLOR COMBINATIONS.**

I developed this workflow for my separate project, [SnapScreen](https://github.com/AlphaStudioDE/SnapScreen), which integrates with **Creality’s CFS family of automatic filament feeders** and coordinates physical filament changes using the U1’s stock firmware. Other projects can use the same workflow with their own feeders by providing the slot inventory and handling the filament-change requests recorded in the G-code.

![Network lookup finding SnapScreen while configuring a Moonraker connection](docs/screenshots/01-snapscreen-network-discovery.png)

*Rainbow Orca finds SnapScreen on the local network while configuring a Moonraker connection for the Snapmaker U1.*

![Physical filament slots 9 through 16 with color and material profiles](docs/screenshots/02-physical-filament-inventory.png)

*Rainbow Orca displays filament slots grouped by toolhead, with the color and material profile for each slot. Slots 9–16 are visible here.*

### Filament-change optimization

Rainbow Orca tracks which filament is loaded in each toolhead and plans filament use across layers. It prioritizes minimizing physical filament reloads, then reduces toolhead changes among plans with the same reload count. Reusing loaded filament avoids unnecessary unload, reload, and purge cycles.

![Slicer statistics showing 286 toolhead changes and 328 filament changes](docs/screenshots/08-filament-change-optimization.png)

*The sliced job shows 286 toolhead changes and 328 filament changes. Rainbow Orca automatically plans the order across layers to minimize physical filament reloads while meeting the job’s material requirements.*

### SpiderVein / VWS supports

SpiderVein connects slender support branches with cross-braces. I designed it to use less support material and improve stability during printing compared with standard Tree supports. It is available in both automatic and manual modes.

![SpiderVein supports beneath a T-shaped test model](docs/screenshots/07-spidervein-vws-supports.png)

*Cross-braced branches support a wide overhang on a T-shaped test model. The preview reports estimated support material separately.*

### Perforated wipe tower (Rainbow16 Classic)

Small gaps are staggered around the outer wall to reduce the risk of the tower breaking or tipping over if filament buildup on the nozzle or a purge blob catches on it.

![Toolpath preview of the perforated Rainbow16 Classic wipe tower](docs/screenshots/06-perforated-wipe-tower.png)

*The preview shows staggered gaps in the outer perimeter. Rainbow Orca selects one structural material type for the wall and uses matching filaments from base to top so successive layers bond reliably. Filaments that are incompatible with the selected wall material are purged inside the tower.*

## License and credits

Rainbow Orca is based on OrcaSlicer by SoftFever and its contributors. OrcaSlicer builds on [Bambu Studio](https://github.com/bambulab/BambuStudio), [PrusaSlicer](https://github.com/prusa3d/PrusaSlicer), and [Slic3r](https://github.com/Slic3r/Slic3r). Upstream also credits ideas from [SuperSlicer](https://github.com/supermerill/SuperSlicer) and [Cura](https://github.com/Ultimaker/Cura). Justin Levine designed the upstream OrcaSlicer logo.

The slicer source is distributed under the [GNU Affero General Public License v3.0](LICENSE.txt). Component notices include the [Prusa FDM mixer MIT license](src/libslic3r/prusa_fdm_mixer_LICENSE.txt) and the [FilamentColors.xyz optical data attribution](resources/data/filamentcolors_xyz/NOTICE.md). OrcaSlicer's pressure-advance calibration pattern derives from Andrew Ellis's generator and Sineos's earlier generator for Marlin. The optional Bambu networking plugin uses non-free Bambu Lab libraries.

## Build from source on Windows

Install Visual Studio 2026 with the **Desktop development with C++** workload and Windows SDK, Git, and CMake with Visual Studio 2026 generator support. If Strawberry Perl is installed, put CMake ahead of it in PATH.

Open an **x64 Native Tools Command Prompt for Visual Studio** and run the following commands.

~~~bat
git clone https://github.com/AlphaStudioDE/Rainbow-Orca-Slicer.git
cd Rainbow-Orca-Slicer
build_release_vs.bat
~~~

The script builds the dependencies, compiles the slicer, and installs it into the local build directory. Open `build\Rainbow16OrcaSlicer\rainbow16-orca-slicer.exe` from the checkout.

The repository also retains the upstream build scripts and recipes for other platforms. Platform prerequisites are documented in the [OrcaSlicer build guide](https://www.orcaslicer.com/wiki/how_to_build).
