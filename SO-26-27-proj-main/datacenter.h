#ifndef DATACENTER__H
#define DATACENTER__H

#include <stdio.h>
#include <sys/types.h>

#include "resources.h"
#include "constants.h"
#include "filesystem.h"
#include "common.h"

typedef struct {
	Server *servers;			     // List of Servers.
	size_t num_servers;              // Number of Servers.

	VMType vm_types[MAX_VM_TYPES];
    size_t num_vm_types;

	Reservation reservations[MAX_RESERVATIONS];
    size_t num_reservations;

	int configured;		        // Wheter the datacenter is configured or not.
	size_t local_cores;         // Numero de cores da máquina local
	size_t max_threads;         // Numero máximo de threads 
    
	size_t active_vms;          //Contador de VMs ativas

	pthread_mutex_t mutex;      //Restringir o acesso ao DataCenter
	pthread_rwlock_t rw_lock;   //Lock de Leitura/Escrita
	pthread_cond_t cond;        //Variável de condicao - Sinaliza quando sao lançadas novas VMs

	char config_dir[MAX_PATH_SIZE]; //Guarda a diretoria passada no argv[6]

	struct dirent **fileList;       //Array de strings com os paths dos ficheiros conf
	size_t num_conf_files;   //Numero de ficheiros conf obtidos
	size_t next_conf_index;  //Indice do proximo ficheiro conf (para as threads)

	pthread_cond_t all_done;    //Sinaliza quando a ultima VM ativa termina
	int shutting_down;          //Pede a thread de limpeza para terminar

	Registration *cp_buffer;		//Buffer Produtor-Consumidor
	size_t reg_head;
	size_t reg_tail;
	size_t reg_capacity;
	size_t reg_count; 
	pthread_mutex_t reg_mutex;		
	pthread_cond_t reg_not_empty;
	pthread_cond_t reg_not_full;

} DataCenter;

/**
 * Initializes a Data Center.
 *
 * @param dc DataCenter being initialized.
 */
void datacenter_init(DataCenter *dc);

/**
 * Destroys a Data Center.
 *
 * @param dc DatacCenter being destroyed.
 */
void datacenter_destroy(DataCenter *dc);

/**
 * Configures a given Data Center.
 *
 * @param dc Pointer to Datacenter being configured.
 * @param resources Pointer to resources of every PC on the Datacenter.
 *
 * @return 0 on success.
 * @return 1 on error.
 */
int datacenter_configure(DataCenter *dc, size_t num_servers, Resources *resources, size_t max_threads);

/**
 * Defines a VM for the Data Center
 *
 * @param dc Pointer to a Data Center.
 * @param type Pointer to VM type.
 * 
 * @return 0 on success.
 * @return 1 on error.
 */
int datacenter_define_VM(DataCenter *dc, struct VMType *type);

/**
 * Reserves a set of VMs for a given reservation.
 *
 * @param dc Pointer to a Data Center.
 * @param reservation Pointer to a Reservation.
 * 
 * @return 0 on success.
 * @return 1 on error.
 */
int datacenter_reserve(DataCenter *dc, Reservation *reservation);

/**
 * Lists the current state of the Data Center.
 *
 * @param dc Pointer to a Data Center.
 * 
 * @return 0 on success.
 * @return 1 on error.
 */
int datacenter_list(DataCenter *dc);

// Deletes the PENDING reservations of a client that disconnected
void datacenter_remove_pending(DataCenter *dc, int client_id);

/**
 * Executes a reservation, launching the VMs.
 *
 * @param dc Pointer to a Data Center.
 * @param reservation_id ID of the reservation to execute.
 * 
 * @return 0 on success.
 * @return 1 on error.
 */
int datacenter_execute(DataCenter *dc, const char *reservation_id);

/**
 * Executes a delay command.
 * 
 * @param delay_ms Delay in ms.
 */
void datacenter_wait(unsigned int delay_ms);

#endif // DATACENTER__H