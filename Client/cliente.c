/*
 * cliente.c - Cliente TCP con menu de consola (Issue #7).
 *
 * Uso: ./bin/cliente <ip_o_nombre> [puerto]      (puerto por defecto: 5050)
 *
 * Protocolo (Issue #3): mensajes mensaje_t de tamano fijo (3040 bytes).
 * Se envia con send() repetido y se recibe con recv() repetido hasta
 * completar exactamente sizeof(mensaje_t) bytes.
 */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <math.h>
#include <netdb.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <unistd.h>

#include "../Common/protocolo.h"

#define PUERTO_DEFAULT "5050"
#define LINEA_MAX      128

/* ---------------- Red ---------------- */

/* Resuelve el nombre/IP y conecta. Devuelve el socket o -1 (ya imprimio el error). */
static int conectar(const char *host, const char *puerto)
{
    struct addrinfo hints, *lista, *p;
    memset(&hints, 0, sizeof hints);
    hints.ai_family   = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;

    int rc = getaddrinfo(host, puerto, &hints, &lista);
    if (rc != 0) {
        fprintf(stderr, "No se pudo resolver '%s': %s\n", host, gai_strerror(rc));
        return -1;
    }

    int fd = -1, ultimo_errno = 0;
    for (p = lista; p != NULL; p = p->ai_next) {
        fd = socket(p->ai_family, p->ai_socktype, p->ai_protocol);
        if (fd < 0) {
            ultimo_errno = errno;
            continue;
        }
        if (connect(fd, p->ai_addr, p->ai_addrlen) == 0)
            break;
        ultimo_errno = errno;
        close(fd);
        fd = -1;
    }
    freeaddrinfo(lista);

    if (fd < 0)
        fprintf(stderr, "No se pudo conectar a %s:%s (%s).\n"
                        "Verifique que el servidor este encendido, que la IP/puerto "
                        "sean correctos y que no haya un firewall bloqueando.\n",
                host, puerto, strerror(ultimo_errno));
    return fd;
}

/* Devuelve 0 si envio todo, -1 si hubo error. */
static int enviar_todo(int fd, const void *datos, size_t bytes)
{
    const char *buf = datos;
    while (bytes > 0) {
        ssize_t n = send(fd, buf, bytes, MSG_NOSIGNAL);
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        buf   += n;
        bytes -= (size_t)n;
    }
    return 0;
}

/* Devuelve 0 si recibio todo, 1 si el servidor cerro la conexion, -1 si hubo error. */
static int recibir_todo(int fd, void *datos, size_t bytes)
{
    char *buf = datos;
    while (bytes > 0) {
        ssize_t n = recv(fd, buf, bytes, 0);
        if (n == 0)
            return 1;
        if (n < 0) {
            if (errno == EINTR)
                continue;
            return -1;
        }
        buf   += n;
        bytes -= (size_t)n;
    }
    return 0;
}

/* ---------------- Entrada del usuario ---------------- */

/* Lee una linea de stdin. Devuelve 0 si hay EOF (Ctrl+D). */
static int leer_linea(const char *prompt, char *out, size_t max)
{
    printf("%s", prompt);
    fflush(stdout);
    if (fgets(out, (int)max, stdin) == NULL)
        return 0;
    size_t n = strlen(out);
    if (n > 0 && out[n - 1] == '\n') {
        out[n - 1] = '\0';
    } else {                                /* linea mas larga que el buffer: descartar resto */
        int c;
        while ((c = getchar()) != '\n' && c != EOF)
            ;
    }
    return 1;
}

/* Convierte texto a numero finito. 0 si es valido, -1 si no. */
static int leer_numero(const char *texto, double *valor)
{
    char *fin;
    errno = 0;
    double v = strtod(texto, &fin);
    if (fin == texto || errno == ERANGE || !isfinite(v))
        return -1;
    while (*fin == ' ' || *fin == '\t')
        fin++;
    if (*fin != '\0')
        return -1;
    *valor = v;
    return 0;
}

/*
 * Pide un numero hasta que sea valido. Devuelve 1 si lo obtuvo, 0 si hubo EOF.
 * Si entero != 0 exige un entero; el valor debe estar en [min, max].
 */
static int pedir_numero(const char *prompt, int entero, double min, double max, double *valor)
{
    char linea[LINEA_MAX];
    for (;;) {
        if (!leer_linea(prompt, linea, sizeof linea))
            return 0;
        double v;
        if (leer_numero(linea, &v) < 0) {
            printf("  Entrada invalida: escriba un numero.\n");
            continue;
        }
        if (v < min || v > max) {
            printf("  Debe estar entre %.0f y %.0f.\n", min, max);
            continue;
        }
        if (entero && v != (double)(long long)v) {   /* ya esta acotado: el cast es seguro */
            printf("  Debe ser un numero entero.\n");
            continue;
        }
        *valor = v;
        return 1;
    }
}

static void mostrar_menu(void)
{
    printf("\n===== Consulta de viviendas (California Housing) =====\n");
    printf("  1. Buscar por antiguedad exacta (housing_median_age)\n");
    printf("  2. Buscar por rango de valor (median_house_value)\n");
    printf("  0. Salir\n");
}

/* ---------------- Consulta ---------------- */

static void mostrar_respuesta(const mensaje_t *r)
{
    if (r->tipo == MSG_ERROR) {
        const char *causa = "error desconocido";
        switch (r->codigo_error) {
        case ERR_ARCHIVO:    causa = "el servidor no pudo leer el archivo de datos"; break;
        case ERR_PARAMETROS: causa = "parametros invalidos";                         break;
        case ERR_FORMATO:    causa = "archivo de datos mal formado";                 break;
        }
        printf("\nEl servidor devolvio un error (%d): %s.\n", r->codigo_error, causa);
        return;
    }
    if (r->tipo != MSG_RESPUESTA) {
        printf("\nRespuesta inesperada del servidor (tipo %d).\n", r->tipo);
        return;
    }
    if (r->total_encontrados == 0) {
        printf("\nSin resultados.\n");
        return;
    }

    printf("\nColumnas: longitude,latitude,housing_median_age,total_rooms,total_bedrooms,"
           "population,households,median_income,median_house_value\n");
    /* El servidor garantiza '\0' al final, pero no se confia ciegamente. */
    char datos[TAM_DATOS];
    memcpy(datos, r->datos, sizeof datos);
    datos[sizeof datos - 1] = '\0';
    printf("%s", datos);

    printf("\nTotal de coincidencias: %d. Mostrando %d.\n", r->total_encontrados, r->num_devueltos);
    if (r->hay_mas)
        printf("Hay %d registro(s) mas que no se muestran (maximo %d por consulta).\n",
               r->total_encontrados - r->num_devueltos, MAX_REGISTROS_RESP);
}

/*
 * Envia la consulta y espera la respuesta.
 * Devuelve 0 si se pudo seguir, -1 si la conexion se perdio.
 */
static int hacer_consulta(int fd, int criterio, double p1, double p2)
{
    mensaje_t msg, resp;
    memset(&msg, 0, sizeof msg);
    msg.tipo     = MSG_CONSULTA;
    msg.criterio = criterio;
    msg.param1   = p1;
    msg.param2   = p2;

    if (enviar_todo(fd, &msg, sizeof msg) < 0) {
        fprintf(stderr, "\nNo se pudo enviar la consulta (%s). Conexion perdida.\n", strerror(errno));
        return -1;
    }
    int rc = recibir_todo(fd, &resp, sizeof resp);
    if (rc == 1) {
        fprintf(stderr, "\nEl servidor cerro la conexion (se cayo o se detuvo).\n");
        return -1;
    }
    if (rc < 0) {
        fprintf(stderr, "\nError al recibir la respuesta (%s). Conexion perdida.\n", strerror(errno));
        return -1;
    }
    mostrar_respuesta(&resp);
    return 0;
}

int main(int argc, char *argv[])
{
    if (argc < 2 || argc > 3) {
        fprintf(stderr, "Uso: %s <ip_o_nombre> [puerto]   (puerto por defecto: %s)\n",
                argv[0], PUERTO_DEFAULT);
        return EXIT_FAILURE;
    }
    const char *host   = argv[1];
    const char *puerto = (argc == 3) ? argv[2] : PUERTO_DEFAULT;

    char *fin;
    long pn = strtol(puerto, &fin, 10);
    if (*puerto == '\0' || *fin != '\0' || pn < 1 || pn > 65535) {
        fprintf(stderr, "Puerto invalido: '%s' (debe estar entre 1 y 65535).\n", puerto);
        return EXIT_FAILURE;
    }

    int fd = conectar(host, puerto);
    if (fd < 0)
        return EXIT_FAILURE;
    printf("Conectado a %s:%s\n", host, puerto);

    int perdida = 0;
    for (;;) {
        mostrar_menu();

        char linea[LINEA_MAX];
        if (!leer_linea("Opcion: ", linea, sizeof linea))
            break;                                   /* EOF: salir limpio */

        double op;
        if (leer_numero(linea, &op) < 0 || op < 0 || op > 2 || op != (double)(int)op) {
            printf("Opcion invalida. Escriba 0, 1 o 2.\n");
            continue;
        }

        if (op == 0)
            break;

        double p1 = 0, p2 = 0;
        int criterio;
        if (op == 1) {
            criterio = CRIT_EDAD;
            if (!pedir_numero("Edad (entero 1-52): ", 1, EDAD_MIN, EDAD_MAX, &p1))
                break;
        } else {
            criterio = CRIT_RANGO_VALOR;
            if (!pedir_numero("Valor minimo: ", 0, 0, 1e12, &p1))
                break;
            for (;;) {
                if (!pedir_numero("Valor maximo: ", 0, 0, 1e12, &p2))
                    goto salir;
                if (p2 >= p1)
                    break;
                printf("  El maximo debe ser mayor o igual al minimo (%.0f).\n", p1);
            }
        }

        if (hacer_consulta(fd, criterio, p1, p2) < 0) {
            perdida = 1;
            break;
        }
    }
salir:
    if (!perdida) {
        mensaje_t fin_msg;
        memset(&fin_msg, 0, sizeof fin_msg);
        fin_msg.tipo = MSG_TERMINAR;
        enviar_todo(fd, &fin_msg, sizeof fin_msg);
    }
    close(fd);
    printf("Desconectado.\n");
    return perdida ? EXIT_FAILURE : EXIT_SUCCESS;
}
