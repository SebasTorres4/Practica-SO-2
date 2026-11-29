/*
 * protocolo.h - Contrato compartido entre cliente y servidor (FIFO y SHM).
 *
 * Define lo acordado en la Issue #10: criterios de busqueda, codigos de
 * error, tope de registros por respuesta y el formato del mensaje.
 * Lo usan la busqueda en el CSV, las dos versiones del servidor y los
 * dos clientes, asi que cualquier cambio aqui debe avisarse al grupo.
 */
#ifndef PROTOCOLO_H
#define PROTOCOLO_H

#include <stdint.h>

/* ---------- Tipos de mensaje ---------- */
#define MSG_CONSULTA   1
#define MSG_RESPUESTA  2
#define MSG_ERROR      3
#define MSG_TERMINAR   4
#define MSG_SIN_RESULTADOS 5

/* ---------- Criterios de busqueda ---------- */
#define CRIT_EDAD         1   /* housing_median_age exacta (param1, entero 1..52) */
#define CRIT_RANGO_VALOR  2   /* median_house_value en [param1, param2]           */

#define EDAD_MIN  1
#define EDAD_MAX  52

/* ---------- Codigos de retorno de la busqueda (negativos = error) ---------- */
#define ERR_ARCHIVO    (-1)   /* no se pudo abrir o leer el CSV                   */
#define ERR_PARAMETROS (-2)   /* criterio o parametros invalidos                  */
#define ERR_FORMATO    (-3)   /* linea mas larga que el buffer o mal formada      */

/* ---------- Limites ---------- */
#define MAX_REGISTROS_RESP  20     /* maximo de registros en una respuesta        */
#define TAM_DATOS           3000   /* bytes del campo datos del mensaje           */
#define TAM_LINEA           512    /* buffer de lectura por linea del CSV         */

/* ---------- Mensaje de tamano fijo ----------
 * Se envia con una sola escritura de sizeof(mensaje_t) bytes y se lee con una
 * sola lectura del mismo tamano. En Linux, una escritura de hasta PIPE_BUF
 * (4096) bytes en una FIFO es atomica, por eso el mensaje no se parte ni se
 * mezcla con otros.
 */
typedef struct {
    int32_t tipo;               /* MSG_CONSULTA, MSG_RESPUESTA, MSG_ERROR, MSG_TERMINAR */
    int32_t criterio;           /* CRIT_EDAD o CRIT_RANGO_VALOR (solo en consultas)     */
    double  param1;             /* edad, o minimo del rango                             */
    double  param2;             /* maximo del rango (se ignora en CRIT_EDAD)            */
    int32_t total_encontrados;  /* coincidencias en todo el archivo                     */
    int32_t num_devueltos;      /* registros incluidos en datos (<= MAX_REGISTROS_RESP) */
    int32_t hay_mas;            /* 1 si total_encontrados > num_devueltos               */
    int32_t codigo_error;       /* 0 sin error; negativo (ERR_*) en MSG_ERROR           */
    char    datos[TAM_DATOS];   /* registros, una linea por registro, terminado en '\0' */
} mensaje_t;

/* Si alguien cambia los campos y el tamano deja de ser 3040, no compila. */
_Static_assert(sizeof(mensaje_t) == 3040, "mensaje_t debe medir 3040 bytes");
_Static_assert(sizeof(mensaje_t) <= 4096, "mensaje_t debe caber en PIPE_BUF");

#endif /* PROTOCOLO_H */