/*
 * csv_search.h - Busqueda secuencial de registros en el CSV (Issue #1).
 *
 * La usan el servidor FIFO y el servidor de memoria compartida. No sabe nada
 * de IPC: recibe los parametros de la consulta y deja los resultados en un
 * buffer que le entrega quien la llama (por ejemplo, el campo datos de un
 * mensaje_t).
 */
#ifndef CSV_SEARCH_H
#define CSV_SEARCH_H

#include <stddef.h>

/*
 * Busca en el CSV los registros que cumplen el criterio.
 *
 *   ruta_csv      ruta del archivo CSV (la primera linea es el encabezado).
 *   criterio      CRIT_EDAD       -> housing_median_age == param1 (entero 1..52)
 *                 CRIT_RANGO_VALOR-> param1 <= median_house_value <= param2
 *   param1,param2 parametros del criterio (ver arriba).
 *   salida        buffer donde se copian los primeros registros coincidentes,
 *                 una linea por registro (terminada en '\n'), y al final '\0'.
 *   tam_salida    tamano de salida en bytes (por ejemplo, TAM_DATOS).
 *   num_devueltos (salida) cuantos registros se copiaron en salida. Nunca es
 *                 mayor que MAX_REGISTROS_RESP.
 *
 * Retorno:
 *   N >= 1  total de coincidencias en TODO el archivo (aunque solo se copien
 *           los primeros MAX_REGISTROS_RESP).
 *   0       no hay coincidencias.
 *   ERR_ARCHIVO     (-1) no se pudo abrir o leer el CSV.
 *   ERR_PARAMETROS  (-2) criterio o parametros invalidos.
 *   ERR_FORMATO     (-3) linea mas larga que TAM_LINEA o mal formada.
 *
 * Si hay error, salida queda vacia (cadena "") y *num_devueltos vale 0.
 *
 * Quien la llama arma el mensaje: total_encontrados = retorno,
 * hay_mas = (retorno > *num_devueltos). El aviso "sin resultados" (retorno 0)
 * lo muestra el cliente. Ver tests/buscar_cli.c para un ejemplo completo.
 */
int buscar_registros(const char *ruta_csv, int criterio,
                     double param1, double param2,
                     char *salida, size_t tam_salida, int *num_devueltos);

#endif /* CSV_SEARCH_H */