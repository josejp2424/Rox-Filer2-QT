# Rox-Filer2-QT 1.0.22

Para la integración con Luvarek, se recomienda Luvarek 0.1.3 o posterior. Los iconos de los archivos `.desktop` se resuelven por nombre desde el tema activo, hicolor y las rutas XDG/Flatpak.

Gestor de archivos independiente escrito en C++/Qt6, con pestañas, vista dividida, panel de lugares, montaje de unidades e imágenes y un escritorio nativo para X11/XLibre. Incluye un modo separado de iconos de unidades para SonicDE.

## Capturas de pantalla

![ROX-Filer2-QT en disposición compacta y preferencias de apariencia en LUVAREK](screenshot/compacta.webp)

*Disposición compacta en LUVAREK Desktop Environment, con las preferencias de apariencia abiertas.*

## Apariencia

Los estilos nativos Qt6 como Breeze y Kvantum se conservan cuando están activos. Si Qt selecciona por sí mismo un estilo genérico (como Windows o Fusion), ROX-Filer2-QT dibuja barras de desplazamiento finas y redondeadas usando la paleta Qt activa, también en las ventanas administrativas. En LUVAREK (incluido `luvarek-external`) se aplica el mismo diseño solo a las barras de desplazamiento, sin sustituir el estilo del escritorio. No se sobrescriben hojas de estilo explícitas de la aplicación.

Los archivos y carpetas creados, copiados, renombrados o modificados recientemente aparecen en **negrita** durante cinco minutos por defecto, incluso si los crea otra aplicación. El tiempo puede cambiarse o desactivarse en Opciones → Apariencia → Archivos recientes en negrita (minutos). Se utilizan las fechas de modificación y cambio de metadatos de Linux; la indicación también funciona al volver a abrir una carpeta y en el escritorio Qt nativo. Las sesiones administrativas conservan sus propias preferencias.

### Disposición compacta

Además de la disposición clásica (barra de menús, dos barras de herramientas y barra de estado), hay una disposición **compacta**: una sola barra con íconos de línea (atrás, adelante, subir, nueva carpeta, cortar, copiar, pegar, renombrar, papelera, vista, propiedades, buscar, panel lateral y ☰), el panel lateral a toda altura con el lugar actual resaltado, y la ubicación (Personal › …) con la cantidad de elementos al pie. Los menús de siempre están en ☰ (F10) y todos los atajos siguen funcionando.

Se elige en Opciones → Apariencia → Disposición de la ventana, o en Ver → Disposición compacta, y cambia en vivo en todas las ventanas. Se dibuja solo con la paleta Qt activa (sin hojas de estilo), así que sigue el tema de LUVAREK, qt6ct y las ventanas administrativas. La barra de título la sigue dibujando el gestor de ventanas. La disposición clásica es la predeterminada y no cambia.

## Deshacer

Editar → Deshacer (Ctrl+Z) revierte hasta 50 operaciones recientes de archivos en el proceso actual: copiar, mover, enviar a la papelera, renombrar, crear carpetas o archivos y enlaces. ROX comprueba la identidad del elemento y, para copias de archivos regulares y archivos nuevos, también el tamaño y la fecha de modificación. Los movimientos y renombrados conservan el contenido actual. Deshacer una copia la envía a la papelera, incluso las carpetas copiadas (su contenido no se comprueba recursivamente). El borrado definitivo, los reemplazos y las fusiones de carpetas no se pueden deshacer. Las transferencias con seguimiento mantienen la sincronización final del destino.

## Capacidad de respuesta

La detección de unidades, el recuento de elementos y la consulta de espacio libre se realizan en segundo plano para reducir las esperas en carpetas grandes y recursos de red.

## Iconos del escritorio

En Preferencias del escritorio → Iconos del escritorio se puede elegir, para Inicio, Navegador, Terminal y Papelera, si se muestran, qué icono usan (archivo de imagen o nombre de ícono del tema) y qué comando ejecutan. Si el comando queda vacío se usa la acción predeterminada: Inicio abre ROX-Filer en la carpeta personal, Navegador abre el primero instalado de essorabrowser, firefox, yandex-browser y otros navegadores comunes, Terminal abre la primera instalada de essoraterm, lxterminal, urxvt y otras terminales comunes, y Papelera abre la papelera en ROX-Filer. El menú del clic derecho de cada uno tiene "Icono y comando…". Los valores de `desktop.conf` de la versión GTK3 se importan una sola vez.

## ROX-Filer como administrador

`roxfiler-qt-root` (el lanzador "ROX-Filer2-QT (Administrador)") usa primero Polkit (`pkexec`). Si no se puede usar —falta pkexec, el servicio `polkitd` no está activo o no hay agente de autenticación, algo común en Void— usa `sudo` con su propio diálogo gráfico de contraseña; tu usuario tiene que poder usar sudo. En Void, para usar Polkit: `ln -s /etc/sv/polkitd /var/service/` y un agente gráfico en la sesión. `ROX_QT_ROOT_METHOD=pkexec` o `=sudo` fuerza un método.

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
- Las ventanas normales y el escritorio priorizan el estilo, paleta e iconos Qt6 de la sesión. LUVAREK tiene prioridad en su propia sesión; SonicDE, KDE Plasma y LXQt conservan su integración nativa. En escritorios ligeros sin estilo nativo se prefiere qt6ct configurado y, como último recurso, el plugin de plataforma GTK3 si está disponible. ROX no selecciona explícitamente Fusion; si no encuentra integración, Qt decide su estilo predeterminado. Las ventanas administrativas conservan una copia validada del tema Qt y no reutilizan procesos root con otra apariencia. Si no se puede recrear de forma segura el estilo exacto, root conserva el estilo de sistema resuelto y la paleta heredada. La equivalencia visual depende del tema y Qt instalados.
- Los estilos Qt6 genéricos y LUVAREK utilizan barras redondeadas con los colores del tema y arrastre nativo; Breeze y Kvantum conservan las suyas.
- Las filas de unidades permiten seleccionar, abrir con el teclado, desmontar mediante el icono de expulsión y soltar archivos en unidades montadas.

## Atención

El source está preparado para compilar con Qt6 y libX11 de desarrollo. Esta
entrega necesita pruebas de compilación y funcionamiento en el sistema destino.
No se afirma compatibilidad con Wayland, ROX PuppyPin XML ni paridad total
con todas las opciones avanzadas del escritorio GTK3.


## Celulares, cámaras e iPhone

Igual que Rox-Filer2 GTK3, sin GVfs: los dispositivos aparecen en
**Dispositivos portátiles** (lista de Dispositivos, escritorio Qt6 y modo
SonicDE). Un clic los monta y abre; la flecha de expulsión los desmonta.

- Android/MTP: `simple-mtpfs` (o `jmtpfs`). El teléfono debe estar en modo
  *Transferencia de archivos*.
- Cámaras PTP: `gphoto2` + `gphotofs`.
- iPhone/iPad: `idevice_id` + `ifuse` (`ideviceinfo` para el nombre). El
  equipo tiene que estar desbloqueado y emparejado (“Confiar”).

Se montan en `/media/$USUARIO` si se puede escribir ahí; si no, en
`$XDG_RUNTIME_DIR/rox-filer2-media` (root usa `/media`). Son los mismos
directorios que usa la versión GTK3. `jmtpfs` permite seleccionar varios teléfonos por bus y dispositivo; los helpers antiguos y PTP conservan sus limitaciones. Las notificaciones USB actualizan la detección en segundo plano, con sondeo de respaldo. Se verifica el desmontaje real y se coordinan las copias/movimientos con la expulsión entre procesos ROX del mismo usuario efectivo. Solo se limpian directorios vacíos creados por el proceso actual; no se reutilizan directorios preexistentes automáticamente.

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
