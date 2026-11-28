# Rox-Filer2-QT 1.0.16

Gestor de archivos independiente escrito en C++/Qt6, con pestañas, vista dividida, panel de lugares, montaje de unidades e imágenes y un escritorio nativo para X11/XLibre. Incluye un modo separado de iconos de unidades para SonicDE.

## Línea de comandos

Acepta la misma línea de comandos que Rox-Filer2 2.14 (`rox-filer2-qt --help`).
Una segunda llamada le pasa el pedido al filer que ya está abierto y termina;
`-n` arranca una instancia aparte.

```sh
rox-filer2-qt ~/Descargas            # abrir una carpeta (o ejecutar/abrir un archivo)
rox-filer2-qt -s ~/notas/todo.txt    # abrir la carpeta y seleccionar el archivo
rox-filer2-qt -x ~/notas             # la carpeta cambió: volver a leerla
rox-filer2-qt -D /media/usb          # cerrar lo que muestra /media/usb
rox-filer2-qt --pair ~/a ~/b         # dos carpetas lado a lado
rox-filer2-qt --desktop-refresh      # refrescar el escritorio en marcha
```

En Opciones → General → *Nuevas instancias de Rox-Filer2-QT* se elige Nueva
ventana (predeterminado) o Nueva pestaña, como en GTK3. Los paneles heredados
(`-t/-B/-l/-r/-b`) todavía no están implementados y lo avisan.

## Comandos

```sh
./dependencies.sh --check
PACKAGE_DEB=0 JOBS=4 ./build.sh
./build-qt/rox-filer2-qt --desktop
```

En Debian/Devuan/Essora, `./build.sh` genera el .deb automáticamente cuando
las herramientas necesarias están disponibles. En Void, `./build-void.sh`
compila con el Qt6 del sistema, sin generar .deb.

Para usar el escritorio desde el inicio de Fluxbox2-Qt, añadí a su inicio:

```sh
rox-filer2-qt --desktop &
```

`rox-qt-drives --force` sigue siendo el acompañante de unidades para SonicDE;
también se inicia mediante `--desktop` cuando está activado el modo SonicDE. No
arranques el escritorio GTK3 y el Qt6 a la vez.

## Funciones

- Wallpaper nativo Qt6: relleno, ajuste, centrado, estiramiento y mosaico.
- Iconos del directorio `~/Desktop`, aplicaciones `.desktop`, Inicio,
  Navegador, Terminal y Papelera.
- Menús contextuales, diálogos, preferencias y cambio de iconos hechos con Qt6.
- Unidades montables y desmontables, imágenes ISO/SFS/SquashFS administradas
  por ROX, con la misma lógica de seguridad del gestor de archivos.
- Copiar, mover y enlazar archivos desde el escritorio; utiliza el motor de
  transferencia Qt6 con progreso y sincronización final del destino.
- Lectura inicial de configuraciones y posiciones de GTK3 sin modificarlas.
- 11 catálogos de idiomas: interfaz principal traducida; algunos mensajes
  avanzados nuevos aún pueden aparecer en inglés.

## Vista previa y apariencia

- Con `mpv` instalado, la vista previa de audio se activa al dejar el puntero sobre un archivo durante un segundo.
- La vista previa de video con sonido es opcional y está desactivada por defecto. Se puede activar desde Opciones → Vista previa y multimedia. En Wayland y en sesiones root que usan `run-as-spot`, se utiliza solo el audio cuando no se puede incrustar el video.
- Las ventanas normales y el escritorio pueden utilizar el tema GTK3 del usuario mediante `qt6-gtk-platformtheme`. Las ventanas administrativas conservan una copia validada de la apariencia del usuario.
- Las filas de unidades permiten seleccionar, abrir con el teclado, desmontar mediante el icono de expulsión y soltar archivos en unidades montadas.

## Atención

El source está preparado para compilar con Qt6 y libX11 de desarrollo. Esta
entrega necesita pruebas de compilación y funcionamiento en el sistema destino.
No se afirma compatibilidad con Wayland, ROX PuppyPin XML ni paridad total
con todas las opciones avanzadas del escritorio GTK3.


## Selección explícita de escritorio

Abrí **ROX-Filer2-Qt → Opciones → Iconos de unidades del escritorio**.

- **Forzar modo SonicDE** desactivado (predeterminado): `rox-filer2-qt --desktop`
  administra fondo, archivos, accesos directos y unidades desde Qt6. Los iconos
  de particiones se organizan según la disposición importada de GTK3, cuando
  existe, o automáticamente a la derecha.
- **Forzar modo SonicDE** activado: solo se ejecuta `rox-qt-drives` y el fondo
  queda en manos de SonicDE. La detección de SonicDE por variables de sesión o
  por programas instalados no cambia este modo.
- En el escritorio Qt6, clic derecho → Preferencias permite elegir el modo
  y activar/desactivar la organización automática de las particiones.
- Para volver al escritorio Qt6 desde SonicDE, desactivá el interruptor e
  iniciá `rox-filer2-qt --desktop` desde el autoinicio de Fluxbox2-Qt.

El modo se guarda únicamente en la configuración Qt6 del usuario. No se
modifica la configuración de ROX-Filer2 GTK3. El antiguo comando manual
`rox-qt-drives --force` sigue disponible para depuración; no es autoinicio.

Consulte [README en inglés](README.md), [dependencias](docs/DEPENDENCIES.md) y el [changelog unificado](CHANGELOG.md).
