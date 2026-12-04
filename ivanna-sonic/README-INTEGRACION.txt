
1) Crear una rama de integración separada. No copiar estos archivos encima de
   los archivos existentes ni reemplazar FusedControlsBridge, omega_effect,
   FusedChain, IvannaOmegaFile o ProfileApplier.

2) Copiar el directorio `server/` y `docker-compose.yml` a un directorio
   `ivanna-sonic/` fuera de la app Android. Copiar `.env.example` como `.env`
   y generar secretos largos y aleatorios. No subir `.env` a Git.

3) Levantar el servicio:
     docker compose up -d --build
     docker compose ps
     curl http://127.0.0.1:8788/health

4) La API queda enlazada a 127.0.0.1 del host por defecto. Para acceso remoto,
   poner un reverse proxy HTTPS delante y restringir firewall. No publicar
   MinIO, PostgreSQL ni el puerto de control directamente a Internet.

5) Añadir los tres Kotlin nuevos a:
   app/src/main/java/com/ivanna/omega/sonic/
   El módulo Android debe tener kotlinx-coroutines-android disponible. Antes
   de añadir una versión nueva, revisar la versión ya usada por el repo para
   evitar duplicar o degradar dependencias.

6) Añadir BuildConfig.SONIC_BASE_URL o pasar la URL desde configuración local.
   No insertar SONIC_API_TOKEN en el código fuente ni en el APK. Obtenerlo de
   un mecanismo seguro de provisioning; para uso personal puede inyectarse
   desde configuración privada, pero un token fijo dentro del APK se puede
   extraer. En una distribución multiusuario se necesita identidad por
   dispositivo/usuario y tokens revocables.

7) El proveedor de documentos Android debe entregar un URI de WAV/FLAC. No
   mover ni borrar la fuente seleccionada. La subida se hace con streaming
   HTTP chunked para no cargar 700 MB en RAM.

8) Verificar primero con un WAV corto PCM_24 / 192000 Hz y luego un FLAC real.
   Comprobar en el JSON: sample_rate_hz=192000, subtype=PCM_24 y SHA-256.
   El archivo almacenado debe tener el mismo hash que el archivo local.

9) Después probar pistas largas, pausas de red, reinicio de API, reinicio de
   worker y reintento de trabajo. Los leases recuperan trabajos cuyo worker
   murió. El diseño no borra originales al terminar el análisis.

10) Escalar workers:
      docker compose up -d --scale worker=4
    Para nodos físicos distintos, usar un endpoint MinIO/S3 accesible por
    todos y un PostgreSQL central; no usar volúmenes locales privados por nodo.

11) Monitorizar:
      GET /health
      estado de GET /v1/jobs/{job_id}
      logs API/worker
      métricas del host: CPU, RAM, disco, temperatura y red.
    La integración futura con ARTEX/MCP debe ser de solo lectura al principio.
    No crear puentes a OmniRoute ni depender de él para analizar audio.

13) Seguridad de datos:
    - mantener bucket privado;
    - activar TLS en el borde;
    - rotar tokens;
    - backups cifrados de PostgreSQL y object storage;
    - definir política de retención y borrado explícito;
    - confirmar derechos/licencias para todo el material subido;
    - no incluir secretos dentro de JSON de perfiles o logs.
