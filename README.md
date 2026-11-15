# Rainbow Orca

Rainbow Orca is an [OrcaSlicer](https://github.com/OrcaSlicer/OrcaSlicer) fork for the Snapmaker U1. It includes Rainbow Spectrum color recipes, Rainbow16 filament-slot mapping, SpiderVein supports, and the Rainbow16 Classic wipe tower.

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

## License and credits

Rainbow Orca is based on OrcaSlicer by SoftFever and its contributors. OrcaSlicer builds on [Bambu Studio](https://github.com/bambulab/BambuStudio), [PrusaSlicer](https://github.com/prusa3d/PrusaSlicer), and [Slic3r](https://github.com/Slic3r/Slic3r). Upstream also credits ideas from [SuperSlicer](https://github.com/supermerill/SuperSlicer) and [Cura](https://github.com/Ultimaker/Cura). Justin Levine designed the upstream OrcaSlicer logo.

The slicer source is distributed under the [GNU Affero General Public License v3.0](LICENSE.txt). Component notices include the [Prusa FDM mixer MIT license](src/libslic3r/prusa_fdm_mixer_LICENSE.txt) and the [FilamentColors.xyz optical data attribution](resources/data/filamentcolors_xyz/NOTICE.md). OrcaSlicer's pressure-advance calibration pattern derives from Andrew Ellis's generator and Sineos's earlier generator for Marlin. The optional Bambu networking plugin uses non-free Bambu Lab libraries.
