#include <sys/socket.h>
#include <arpa/inet.h>
#include <stdio.h>
#include <stdlib.h>
#include <errno.h>
#include <stdint.h>
#include <unistd.h>
#include <pthread.h>
#include <string.h>
#include <signal.h>
#include "../Common/protocolo.h"
#include "../Common/csv_search.h"

#define PUERTO_DEFAULT 5050
#define COLA_CLIENTES 5
#define RECV_RET_SIN_DATOS -1
#define RECV_RET_ERROR -2
#define SEND_RET_ERROR -1

static volatile sig_atomic_t detener = 0;

static void manejar_sigint(int senal)
{
    (void)senal;
    detener = 1;
}

static void error(const char *msg)
{
    perror(msg);
    exit(EXIT_FAILURE);
}

int recibir_todo(int fd_cliente, void *datos, int bytes)
{
    char *buf = datos;
    while (bytes > 0)
    {
        ssize_t bytes_recibidos = recv(fd_cliente, buf, bytes, 0);
        if (bytes_recibidos == 0)
            return RECV_RET_SIN_DATOS;
        if (bytes_recibidos < 0)
        {
            // en caso de que la operación haya sido interrumpida por una señal
            if (errno == EINTR)
                continue;
            return RECV_RET_ERROR;
        }
        // se desplaza el pointer de buf para empezar a escribir desde donde la última escritura terminó
        buf += bytes_recibidos;
        // se descuenta los bytes ya recibidos antes de esperar más datos
        bytes -= bytes_recibidos;
    }
    return 0;
}

int enviar_todo(int fd_cliente, const void *datos, int bytes)
{
    const char *buf = datos;
    while (bytes > 0)
    {
        ssize_t bytes_enviados = send(fd_cliente, buf, bytes, MSG_NOSIGNAL);
        if (bytes_enviados < 0)
        {
            // en caso de que la operación haya sido interrumpida por una señal
            if (errno == EINTR)
                continue;
            return SEND_RET_ERROR;
        }
        // se desplaza el pointer de buf para empezar a enviar desde donde el último send terminó
        buf += bytes_enviados;
        // se descuenta los bytes ya enviados antes de enviar más datos
        bytes -= bytes_enviados;
    }
    return 0;
}

void *atender_cliente(void *arg)
{
    // cada hilo recibe su propia copia del descriptor
    int fd_cliente = (int)(intptr_t)arg;
    printf("Atendiendo al cliente con fd %d\n", fd_cliente);
    while (1)
    {
        mensaje_t consulta;
        int resultado = recibir_todo(fd_cliente, &consulta, sizeof consulta);
        if (resultado == RECV_RET_ERROR)
        {
            perror("Error al recibir una consulta\n");
            break;
        }
        if (resultado == RECV_RET_SIN_DATOS)
        {
            fprintf(stderr, "El cliente con fd %d cerró la conexión\n", fd_cliente);
            break;
        }
        if (consulta.tipo == MSG_TERMINAR)
            break;

        int total = ERR_PARAMETROS;
        consulta.num_devueltos = 0;
        consulta.datos[0] = '\0';
        if (consulta.tipo == MSG_CONSULTA)
        { // realizar consulta y guardar resultado
            total = buscar_registros(
                "Dataset/housing.csv",
                consulta.criterio,
                consulta.param1,
                consulta.param2,
                consulta.datos,
                sizeof consulta.datos,
                &consulta.num_devueltos);
        }

        if (total < 0)
        {
            fprintf(stderr, "Consulta fallida (fd %d), código %d\n", fd_cliente, total);
            consulta.tipo = MSG_ERROR;
            consulta.codigo_error = total;
            consulta.total_encontrados = 0;
        }
        else
        {
            consulta.tipo = MSG_RESPUESTA;
            consulta.codigo_error = 0;
            consulta.total_encontrados = total;
        }
        consulta.hay_mas = consulta.total_encontrados > consulta.num_devueltos;

        if (enviar_todo(fd_cliente, &consulta, sizeof consulta) == SEND_RET_ERROR)
        {
            perror("Error al enviar resultados de consulta\n");
            break;
        }
    }
    close(fd_cliente); // único punto de salida: siempre se libera el descriptor
    printf("Cliente con fd %d desconectado\n", fd_cliente);
    return NULL;
}

int main(int argc, char const *argv[])
{
    int puerto = PUERTO_DEFAULT;

    if (argc == 2)
    {
        char *caracter_invalido = NULL;
        errno = 0;
        // leer número en base 10 del string pasado en el primer argumento
        long val = strtol(argv[1], &caracter_invalido, 10);

        if (caracter_invalido == argv[1] || *caracter_invalido != '\0')
        {
            fprintf(stderr, "El puerto debe ser un número entero: '%s'\n", argv[1]);
            return EXIT_FAILURE;
        }
        if (errno == ERANGE || val < 1 || val > 65535)
        {
            fprintf(stderr, "El puerto debe estar entre 1 y 65535\n");
            return EXIT_FAILURE;
        }
        puerto = (int)val;
    }
    else if (argc > 2)
    {
        fprintf(stderr, "Uso: %s [puerto]\n", argv[0]);
        return EXIT_FAILURE;
    }

    int fd_servidor = socket(AF_INET, SOCK_STREAM, 0);
    if (fd_servidor < 0)
        error("No se pudo crear el endpoint para el servidor\n");

    // Permite reiniciar el servidor sin esperar a que se libere el puerto
    int opcion = 1;
    if (setsockopt(fd_servidor, SOL_SOCKET, SO_REUSEADDR, &opcion, sizeof opcion) < 0)
    {
        error("No se pudo asignar el valor '1' a la opción a nivel de socket 'SO_REUSEADDR'\n");
    }

    struct sockaddr_in addr_server = {
        .sin_family = AF_INET,
        .sin_port = htons(puerto),
        .sin_addr.s_addr = htonl(INADDR_ANY)};

    if (bind(fd_servidor, (struct sockaddr *)&addr_server, sizeof addr_server) < 0)
    {
        error("No se pudo vincular el endpoint a la dirección dada\n");
    }

    if (listen(fd_servidor, COLA_CLIENTES) < 0)
    {
        error("El socket no pudo escuchar\n");
    }
    

    // crear un nuevo thread cada que se acepta un cliente para atenderlo
    while (1)
    {
        int fd_cliente = accept(fd_servidor, NULL, NULL);
        if (fd_cliente < 0)
        {
            if (errno == EINTR && detener)
                break;

            if (errno == EINTR)
                continue;

            perror("Un cliente no pudo ser aceptado");
            continue;
        }

        struct sockaddr_in addr_cliente;
        socklen_t len_cliente = sizeof(addr_cliente);

        if (getpeername(fd_cliente, (struct sockaddr *)&addr_cliente, &len_cliente) == 0)
        {
            char ip[INET_ADDRSTRLEN];
            inet_ntop(AF_INET, &addr_cliente.sin_addr, ip, sizeof ip);
            int port = ntohs(addr_cliente.sin_port);
            printf("Cliente conectado desde ip %s a puerto %d\n", ip, port);
        }

        pthread_t hilo;
        int resultado = pthread_create(&hilo, NULL, atender_cliente, (void *)(intptr_t)fd_cliente);
        if (resultado != 0)
        {
            fprintf(stderr, "No se pudo atender al cliente con fd: %d. Error de thread: %s\n", fd_cliente, strerror(resultado));
            close(fd_cliente);
        }
        else
        {
            pthread_detach(hilo); // libera los recursos del hilo cuando termine
        }
    }

    close(fd_servidor);
    printf("\nServidor cerrado\n");
    return 0;
}
