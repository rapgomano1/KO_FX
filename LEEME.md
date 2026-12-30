# KO FX 0.1 (Fase 1)

Estado: codigo fuente SIN compilar ni probar todavia.

## Obtener KO_FX_SETUP.exe sin instalar nada (GitHub)
1. Crea una cuenta en github.com y un repositorio nuevo.
2. Sube el CONTENIDO de esta carpeta (incluida .github) a la raiz del repositorio.
3. Abre Actions > "Compilar KO FX" y espera a que termine.
4. Descarga el archivo KO_FX_SETUP al final de la pagina de esa ejecucion.

## O compilar en tu PC
Instala Visual Studio 2022 (Desarrollo para escritorio con C++), Git, CMake e Inno Setup 6.
Despues haz doble clic en COMPILAR.bat.

## Uso en FL Studio
Instala, abre Options > Manage plugins > Find installed plugins y anade KO FX a un canal del mixer.
Con la reproduccion activa, KO FX graba un ciclo y en el siguiente lo reproduce cortado segun el patron.
IMPORTAR (o soltar un WAV sobre la ventana) usa un archivo; EN VIVO vuelve a la entrada.

## Incluido
CHOPS (8 forward, 8 reverse, patron, Reverse All, Generate, Undo/Redo), Fade, Pitch (tipo varispeed),
Mix, Output, Bypass, importar, arrastrar/guardar WAV (patron con fade, sin pitch ni FX),
6 efectos: Drive, Filter, Chorus, Compressor, Delay, Reverb. Guardado del estado en el proyecto.

## Pendiente
Los demas efectos (Halftime, Resample, Movement, Distortion, EQ 10, Stutter, Tape Stop, Freeze, Gate, Pitch),
modos y graficos por modulo, 800 presets y su navegador, modo Dynamic, bloqueo de parametros,
opciones de frecuencia al exportar, exportar cortes sueltos, 2x, diseno fiel a la imagen, manual completo.

Nota: JUCE tiene licencia propia (juce.com); revisala antes de vender el plugin.
