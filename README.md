# VOZPAINT 0.1
## Compilar
- GitHub (sin instalar nada): sube esta carpeta (incluida .github) a un repositorio, abre Actions y descarga VOZPAINT-VST3.
- En tu PC: Visual Studio 2022 (C++), CMake y Git. `cmake -B build -A x64` y `cmake --build build --config Release`.
## Instalar
Copia `VOZPAINT.vst3` a `C:\Program Files\Common Files\VST3\` y en FL Studio: Options > Manage plugins > Find installed plugins.
## Usar (como efecto en el canal de la voz)
Capture > reproduce la voz > Stop. Pinta sobre la onda. Clic derecho borra. Play (sigue la posición del DAW si está sonando).
Arrastra Drag out a la Playlist, o haz clic para guardar un WAV.
## Pendiente
Mover/copiar regiones, ajuste a la rejilla, zoom vertical, biblioteca de presets, MIDI, efectos extra,
controles avanzados (Decay, Formant, Sub, Width...) y gráficos finos del diseño.
