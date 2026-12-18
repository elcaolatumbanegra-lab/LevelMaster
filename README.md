# LevelMaster (VST3)

Nivelador de volumen + compresor + nitidez + limitador, con modos **Voz** y **Mastering**.

## Compilar (Windows / macOS / Linux)

Requisitos: CMake 3.22+, Git y un compilador C++17 (Visual Studio 2022, Xcode o GCC/Clang).

```bash
cd LevelMaster
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

El `.vst3` se copia solo a la carpeta de VST3 de tu sistema
(Windows: `C:\Program Files\Common Files\VST3`). Reinicia el escaneo de plugins en tu DAW.
Tambien se genera una version Standalone para probar sin DAW.

## Cadena de procesado

1. Entrada (ganancia) + filtro de graves 80 Hz (solo modo Voz)
2. Nivelador: sube/baja suavemente el volumen hacia el "Nivel objetivo" (con puerta para no subir ruido)
3. Compresor soft-knee
4. Nitidez: menos "barro" (300 Hz), mas presencia (3.5-4 kHz) y aire (9-11 kHz)
5. Volumen (empuje hacia el limitador)
6. Limitador lookahead 5 ms con techo ajustable (latencia ~5 ms, la reporta al DAW)

## Parametros

| Parametro | Para que sirve |
|---|---|
| Modo | Voz (tiempos rapidos, filtro de graves) / Mastering (tiempos lentos, suave) |
| Entrada | Ganancia previa |
| Nivel objetivo (RMS) | Volumen al que el nivelador intenta llevar la senal |
| Nivelador (cantidad) | 0 = apagado, 100 = nivela al maximo |
| Compresor umbral / ratio | Control de picos |
| Nitidez | Claridad y brillo |
| Volumen (empuje) | Mas volumen percibido; el limitador evita que pase del techo |
| Techo limitador | Nivel maximo de salida (-1 dB recomendado) |

## Puntos de partida

- Voz: Modo Voz, objetivo -18 dB, nivelador 60%, umbral -18, ratio 2.5, nitidez 40%
- Mastering: Modo Mastering, objetivo -14 dB, nivelador 30%, umbral -12, ratio 1.8, nitidez 20%, techo -1 dB

## Notas

- El techo es de pico de muestra, no true-peak (sin sobremuestreo). Deja -1 dB para margen.
- La interfaz es la generica de JUCE (funcional). Se puede cambiar por una interfaz propia con medidores.
