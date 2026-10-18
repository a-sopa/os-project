#define _XOPEN_SOURCE 700

#include "filesystem.h"

#include <sys/stat.h>
#include <sys/wait.h>
#include <fcntl.h>
#include <limits.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>
#include <dirent.h>


int path_exists(const char *path){
  struct stat st;

  if (stat(path, &st) != 0)
	return 0;

  return S_ISDIR(st.st_mode);
}

int file_exists(const char *path){
  struct stat st;

  if (stat(path, &st) != 0)
	return 0;

  return S_ISREG(st.st_mode);
}

int absolute_path(const char *path, char *buffer, size_t size){
  char *resolved = realpath(path, NULL);

  if (resolved == NULL)
	return 1;

  if (strlen(resolved) >= size) {
	free(resolved);
	return 1;
  }

  strcpy(buffer, resolved);

  free(resolved);
  return 0;
}

static int filter_conf(const struct dirent *entry){
	char *ext = strrchr(entry->d_name, '.'); // ext-> aponta para a extensão do ficheiro de entrada
		return (ext && strcmp(ext, ".conf") == 0); //Verificar se a extensão é .conf
}

int get_conf_files(char *dirpath, struct dirent ***fileList){
  	return scandir(dirpath, fileList, filter_conf, alphasort);
}

int copy_directory(const char *src_dir, const char *reservation_id, const char *vm_id){
	pid_t pid;
	int status;

	//Processo de criação da diretoria
	char vm_dir[PATH_MAX];
	snprintf(vm_dir, sizeof(vm_dir), "/tmp/CloudIST/%s/%s", reservation_id, vm_id);

	switch(pid = fork()){
		case -1:
		perror("fork mdkir error");
		return -1;
		
		case 0: 
		execlp("mkdir", "mkdir", "-p", vm_dir, (char*)NULL); //Chamada ao execl para criar a pasta
		_exit(127);

		default:
		waitpid(pid, &status, 0);
		if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
			return -1; 
		break; 
	}

	//Processo de Cópia da diretoria
	char src_path[PATH_MAX];
	snprintf(src_path, sizeof(src_path), "%s/.", src_dir);

	switch (pid = fork()){
		case -1:
		perror("fork cp error");
		return -1;
		
		case 0:
		execlp("cp", "cp", "-r", src_path, vm_dir, (char*)NULL); //Executar a cópia recursiva
		_exit(127);
		
		default:
		waitpid(pid, &status, 0);
		if (!WIFEXITED(status) || WEXITSTATUS(status) != 0)
			return -1;
		break;
	}
	return 0;
}