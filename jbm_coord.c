#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/wait.h>
#include "jList.h"

jFinished *finishedList = NULL;
jFinished *activeList = NULL;
jFinished *queuedList = NULL;

int back_fd = -1;


//Function to send response to jbm_console.
void send_response(char *msg){
    if (back_fd != -1){
        write(back_fd , msg , strlen(msg));
    }
}


//Prints the active jobs by comparing the active list with the finished.
//If a node is in both lists, due to the priority of the function calls, that means that its in finished.



//Function to send to console a message depending on the flag.
void response_per_flag(char **flag){
    char response[2048];
    int offset = 0;


    if(strcmp(flag[0],"show-finished") == 0){
        offset += snprintf(response + offset, sizeof(response) - offset, "Finished jobs: \n");
        jFinished *tmp = finishedList;
        if( tmp == NULL){
            send_response("none\n");
            return;
        }
        
        while(tmp != NULL){
            offset += snprintf(response + offset, sizeof(response) - offset, "Job id: %d \n", tmp->jobid);
            tmp = tmp->next;
        }
        send_response(response);
        return;

    } else if(strcmp(flag[0],"show-pools") == 0){
        offset += snprintf(response + offset, sizeof(response) - offset, "Active pools: \n");
        for(int i = 0; i < pool_count ; i++){
            offset += snprintf(response + offset, sizeof(response) - offset, "Pool pid: %d | Job count: %d \n", pool_table[i].pid, pool_table[i].job_count);
        }
        send_response(response);
        return;

    } else if(strcmp(flag[0],"show-active") == 0){
        offset += snprintf(response + offset, sizeof(response) - offset, "Active jobs: \n");
        finalize_active_list(&finishedList,&activeList);
        
        if(activeList == NULL){
            send_response("none\n");
            return;
        }

        jFinished *tmp = activeList;
        while(tmp != NULL){
            offset += snprintf(response + offset, sizeof(response) - offset, "Active Job id: %d\n",tmp->jobid);
            tmp = tmp->next;
        }
        send_response(response);
        return;

    } else if(strcmp(flag[0],"status-all") == 0){

        offset += snprintf(response + offset, sizeof(response) - offset, "\nFinished Jobs: \n");
        jFinished *fin = finishedList;
        if(finishedList == NULL){
            offset += snprintf(response + offset, sizeof(response) - offset, "None\n");
        } else {
            while(fin != NULL){
                offset += snprintf(response + offset, sizeof(response) - offset, "Finished Job ID: %d\n", fin->jobid);
                fin = fin->next;
            }
        }

        offset += snprintf(response + offset, sizeof(response) - offset, "\nActive Jobs: \n");
        finalize_active_list(&finishedList,&activeList);

        if(activeList == NULL){
            offset += snprintf(response + offset,sizeof(response) - offset,"None\n");
        }

        jFinished *tmp = activeList;
        while(tmp != NULL){
            offset += snprintf(response + offset, sizeof(response) - offset, "Active Job id: %d\n",tmp->jobid);
            tmp = tmp->next;
        }

        offset += snprintf(response + offset, sizeof(response) - offset, "\nQueued Jobs:\n");
        jFinished *qtmp = queuedList;
        if(queuedList == NULL){
            offset += snprintf(response + offset, sizeof(response) - offset, "None\n");
        } else {
            while(qtmp != NULL){
            offset += snprintf(response + offset, sizeof(response) - offset,"Queued Job ID: %d\n",qtmp->jobid);
            qtmp = qtmp->next;
            }
        }
    
        send_response(response);
    } else if(strcmp(flag[0],"status") == 0){

        int target = atoi(flag[1]);

        finalize_active_list(&finishedList,&activeList);
        if(finishedList != NULL){
            jFinished* tmp = finishedList;
            while(tmp != NULL){
                if(tmp->jobid == target){
                    offset += snprintf(response + offset, sizeof(response) - offset, "\nJob ID: %d Finished.\n", target);
                    send_response(response);
                    return;
                }
                tmp = tmp->next;
            }
        }


        if(activeList != NULL){
            jFinished* tmp = activeList;
            while(tmp != NULL){
                if(tmp->jobid == target){
                    offset += snprintf(response + offset, sizeof(response) - offset, "\nJob ID: %d Active.\n", target);
                    send_response(response);
                    return;
                }
                tmp = tmp->next;
            }
        }


       if(queuedList != NULL){
            jFinished* tmp = queuedList;
            while(tmp != NULL){
                if(tmp->jobid == target){
                    offset += snprintf(response + offset, sizeof(response) - offset, "\nJob ID: %d Queued.\n", target);
                    send_response(response);
                    return;
                }
                tmp = tmp->next;
            }
        }
        offset += snprintf(response + offset, sizeof(response) - offset, "Job with Job ID: %d was not found.\n", target);
        send_response(response);
        return;
    } else if(strcmp(flag[0],"shutdown") == 0){
        finalize_active_list(&finishedList, &activeList);
        send_response("Shutting down...\n");

        
        jFinished *ftmp = finishedList;
        jFinished *atmp = activeList;
        jFinished *qtmp = queuedList;

        int f = 0;
        int a = 0;
        int q = 0;
        while(ftmp != NULL){
            f++;
            ftmp = ftmp->next;
        }

        while(qtmp != NULL){
            q++;
            qtmp = qtmp->next;
        }

        while(atmp != NULL){
            a++;
            atmp = atmp->next;
        }
        offset += snprintf(response + offset, sizeof(response) - offset, "Finished: %d Jobs with %d still in progress and %d queued.\n",f,a,q);
        send_response(response);

        for(int i = 0 ; i < pool_count ; i++){
            if(pool_table[i].pid > 0){
                if(kill(pool_table[i].pid, SIGTERM) != 0){
                    send_response("Problem with SIGTERM.");
                }
                close(pool_table[i].write_fd);
                close(pool_table[i].read_fd);
            }

        }
        
        exit(0);
        
    
    } else if(strcmp(flag[0],"suspend") == 0 || strcmp(flag[0],"resume") == 0){
        send_response("Flag not implemented.");  
    }else{
        send_response("Unknown command");
    }
    
}

//The whole program's daemon that will constantly be kept looping through:
//listening to the finished jobs.
//listening to new commands
//on exit shuts down the pools.
//if nothing is read the program will sleep for 100ms in order to increase hardware efficiency.
void wait_and_read(int fd, int cap) {
    char buffer[256];
    while (1) {
        read_finished_jobs(&finishedList,&activeList,&queuedList);

        ssize_t bytesRead = read(fd, buffer, sizeof(buffer) - 1);

        if (bytesRead == -1) {
            if (errno == EAGAIN || errno == EWOULDBLOCK) {
                usleep(100000);
                continue; 
            }
            perror("Error reading from FIFO");
            exit(1);
        } else if (bytesRead == 0) {
            usleep(100000);
            continue;
        } else {
            buffer[bytesRead] = '\0';

            char *args[64];
            int i = 0;
            char *token = strtok(buffer, " \n\t");
            while (token != NULL && i < 63) {
                args[i++] = token;
                token = strtok(NULL, " \n\t");
            }
            args[i] = NULL;

            if (args[0] == NULL) continue;

            if (strcmp(args[0], "submit") == 0) {
                if (args[1] == NULL) { printf("submit needs a command.\n"); continue; }
                submit_job(args[1], &args[1], cap,&queuedList);
                send_response("Job submitted.\n");
            } else {
                response_per_flag(args);  
            }
        }
    }

    for (int i = 0; i < pool_count; i++)
        close(pool_table[i].write_fd);
    for (int i = 0; i < pool_count; i++)
        waitpid(pool_table[i].pid, NULL, 0);

    printFinishedJobs(finishedList);
}

int jbmin_init(char *name) {
    if (mkfifo(name, 0666) == -1)
        if (errno != EEXIST) { perror("mkfifo"); exit(1); }

    int fd = open(name, O_RDONLY);
    if (fd == -1) { perror("open fifo"); exit(1); }
    return fd;
}

int jbmout_init(void){
    if (mkfifo("jbm_out",0666) == -1){
        if (errno != EEXIST){
            perror("mkfifoback");
            exit(1);
        }
    }
    int fd = open("jbm_out", O_WRONLY);
    if (fd == -1){
        perror("open fifo bakc"); 
        exit(1);
    }
    return fd;

}


int main(int argc, char **argv) {
    if (argc < 5) { 
        printf("Usage: %s -l <path> -n <jobs_pool>\n", argv[0]); 
        return 1; 
    }

    int cap = 5;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            cap = atoi(argv[++i]);
        }
    }
    
    mkdir("outputs",0755);
    spawn_pool(cap);

    int fd = jbmin_init("jbm_in");
    back_fd = jbmout_init();

    fcntl(fd, F_SETFL, O_NONBLOCK);
    wait_and_read(fd,cap);
    unlink("jbm_in");
    unlink("jbm_out");
    return 0;
}