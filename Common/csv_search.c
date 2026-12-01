/*
 * csv_search.c - Busqueda secuencial de registros en el CSV (Issue #1).
 *
 * Idea central: el archivo NUNCA se carga completo en memoria. Se lee con
 * read() en bloques de 4 KB, se arma una linea a la vez en un buffer de
 * 512 bytes, se evalua y se descarta. Por eso la memoria usada es constante
 * (unos 4.5 KB en la pila) sin importar si el CSV pesa 1 MB o 10 GB, y no se
 * necesita malloc (asi que no puede haber fugas de memoria dinamica).
 *
 * Llamadas al sistema que se ven con strace: openat, read (muchas, de 4096
 * bytes) y close.
 */
#define _POSIX_C_SOURCE 200809L

#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "csv_search.h"
#include "protocolo.h"

#define TAM_BLOQUE  4096   /* bytes que se piden al kernel en cada read()        */
#define COL_EDAD    2      /* posicion de housing_median_age  (empieza en 0)     */
#define COL_VALOR   8      /* posicion de median_house_value  (empieza en 0)     */

/* Estado de una busqueda en curso. */
typedef struct {
    int     criterio;
    double  param1, param2;
    char   *salida;          /* donde se copian los registros                    */
    size_t  tam_salida;
    size_t  usado;           /* bytes ya escritos en salida                      */
    int     num_devueltos;   /* registros ya copiados                            */
    int     lleno;           /* 1 si ya no caben mas registros en salida         */
    int     total;           /* coincidencias vistas hasta ahora                 */
    int     es_encabezado;   /* 1 mientras no se haya procesado la primera linea */
} estado_t;

/* Comprueba que el criterio y sus parametros sean validos. Devuelve 0 o ERR_PARAMETROS. */
static int validar_parametros(int criterio, double p1, double p2)
{
    switch (criterio) {
    case CRIT_EDAD:
        /* Se escribe asi (y no "p1 < 1 || p1 > 52") para que NaN tambien falle. */
        if (!(p1 >= EDAD_MIN && p1 <= EDAD_MAX))
            return ERR_PARAMETROS;
        if (p1 != (double)(int)p1)          /* debe ser entero */
            return ERR_PARAMETROS;
        return 0;
    case CRIT_RANGO_VALOR:
        if (!(p1 <= p2))                    /* minimo <= maximo (falla con NaN) */
            return ERR_PARAMETROS;
        return 0;
    default:
        return ERR_PARAMETROS;
    }
}

/*
 * Lee la columna 'indice' (0 = primera) de una linea CSV como numero.
 * Devuelve 0 si pudo, -1 si la columna no existe o no es un numero.
 * Sirve porque el dataset no tiene comas dentro de los campos.
 */
static int campo_numerico(const char *linea, int indice, double *valor)
{
    const char *p = linea;
    for (int i = 0; i < indice; i++) {
        p = strchr(p, ',');
        if (p == NULL)
            return -1;                      /* faltan columnas */
        p++;                                /* saltar la coma */
    }

    char *fin;
    errno = 0;
    double v = strtod(p, &fin);
    if (fin == p || errno == ERANGE)
        return -1;                          /* no habia numero */
    if (*fin != ',' && *fin != '\0')
        return -1;                          /* basura despues del numero */

    *valor = v;
    return 0;
}

/* Devuelve 1 si la linea cumple el criterio, 0 si no, ERR_FORMATO si esta mal formada. */
static int linea_coincide(const char *linea, int criterio, double p1, double p2)
{
    double v;

    if (criterio == CRIT_EDAD) {
        if (campo_numerico(linea, COL_EDAD, &v) < 0)
            return ERR_FORMATO;
        return v == p1;
    }

    if (campo_numerico(linea, COL_VALOR, &v) < 0)
        return ERR_FORMATO;
    return v >= p1 && v <= p2;
}

/*
 * Procesa una linea completa (ya sin el '\n'). Cuenta la coincidencia y, si
 * todavia hay espacio, la copia a la salida. Devuelve 0 o ERR_FORMATO.
 * 'linea' tiene espacio para escribir el '\0' en linea[len].
 */
static int procesar_linea(estado_t *e, char *linea, size_t len)
{
    if (len > 0 && linea[len - 1] == '\r')  /* tolera archivos con fin de linea CRLF */
        len--;
    linea[len] = '\0';

    if (e->es_encabezado) {                 /* la primera linea son los nombres de columna */
        e->es_encabezado = 0;
        return 0;
    }
    if (len == 0)                           /* linea vacia: se ignora */
        return 0;

    int r = linea_coincide(linea, e->criterio, e->param1, e->param2);
    if (r <= 0)
        return r;                           /* 0 = no coincide, <0 = error */

    if (e->total < INT_MAX)                 /* no desbordar el contador */
        e->total++;

    if (!e->lleno && e->num_devueltos < MAX_REGISTROS_RESP) {
        if (e->usado + len + 2 <= e->tam_salida) {      /* registro + '\n' + '\0' */
            memcpy(e->salida + e->usado, linea, len);
            e->usado += len;
            e->salida[e->usado++] = '\n';
            e->salida[e->usado]   = '\0';
            e->num_devueltos++;
        } else {
            e->lleno = 1;                   /* ya no cabe: no se copian mas */
        }
    }
    return 0;
}

int buscar_registros(const char *ruta_csv, int criterio,
                     double param1, double param2,
                     char *salida, size_t tam_salida, int *num_devueltos)
{
    if (ruta_csv == NULL || salida == NULL || tam_salida == 0 || num_devueltos == NULL)
        return ERR_PARAMETROS;

    salida[0] = '\0';
    *num_devueltos = 0;

    int rc = validar_parametros(criterio, param1, param2);
    if (rc < 0)
        return rc;

    int fd = open(ruta_csv, O_RDONLY | O_CLOEXEC);
    if (fd < 0)
        return ERR_ARCHIVO;

    estado_t e = {
        .criterio = criterio, .param1 = param1, .param2 = param2,
        .salida = salida, .tam_salida = tam_salida,
        .es_encabezado = 1,
    };

    char   bloque[TAM_BLOQUE];   /* ultimo trozo leido del archivo     */
    char   linea[TAM_LINEA];     /* linea que se esta armando          */
    size_t len = 0;              /* bytes acumulados en linea          */
    int    error = 0;

    while (error == 0) {
        ssize_t n = read(fd, bloque, sizeof bloque);
        if (n < 0) {
            if (errno == EINTR)
                continue;                   /* una senal interrumpio el read: reintentar */
            error = ERR_ARCHIVO;
            break;
        }
        if (n == 0)
            break;                          /* fin del archivo */

        for (ssize_t i = 0; i < n && error == 0; i++) {
            char c = bloque[i];
            if (c == '\n') {
                error = procesar_linea(&e, linea, len);
                len = 0;
            } else if (len < TAM_LINEA - 1) {
                linea[len++] = c;
            } else {
                error = ERR_FORMATO;        /* linea mas larga que el buffer */
            }
        }
    }

    /* Ultima linea del archivo si no termina en '\n'. */
    if (error == 0 && len > 0)
        error = procesar_linea(&e, linea, len);

    if (close(fd) < 0 && error == 0)
        error = ERR_ARCHIVO;

    if (error < 0) {
        salida[0] = '\0';
        *num_devueltos = 0;
        return error;
    }

    *num_devueltos = e.num_devueltos;
    return e.total;
}
