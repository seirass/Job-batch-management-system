#include <stdio.h>
#include <stdlib.h> 
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/wait.h>
#include <time.h>
#include <pthread.h>


#define MAX_POOLS 10

int pool_count = 0;

//Data structures to hold:
//1. The list of active jobs (jlists).
//2. The list of finished jobs (jFinished).
//3. The process pools. (pool).


 //Global jobid counter.
static int jobid_counter = 1;


typedef struct jList {
    char command[64];
    char **args;
    int jobid;
    time_t submission_time;  
    struct jList *next;
} jList;

typedef struct jFinished {
    int jobid;
    int pid;
    struct jFinished *next;
} jFinished;

typedef struct pool {
    pid_t pid;
    int write_fd;
    int read_fd;
    int job_count;
    int capacity;
} pool;

pool pool_table[MAX_POOLS];

static pthread_mutex_t queue_mutex = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t  queue_cond  = PTHREAD_COND_INITIALIZER;

static jList* job_queue = NULL;

static int worker_read_fd;


//creates a new node for the job list and initializes the fields.
jList* createNode(char* command, char **args) {
    jList* newNode = (jList*)malloc(sizeof(jList));
    if (newNode == NULL) {
        printf("Memory allocation failed\n");
        exit(1);
    }
    

    //Ensure correct string handling and prevent buffer overflows.
    
    strncpy(newNode->command, command, sizeof(newNode->command) - 1);
    newNode->command[sizeof(newNode->command) - 1] = '\0';

    newNode->args = args;
    newNode->next = NULL;
    newNode->submission_time = time(NULL);
    newNode->jobid = jobid_counter++;

    return newNode;
}

//helper function to remove a job node from a finished list. 

jFinished* remove_job_node(jFinished* head, int jobid){
    jFinished *curr = head, *prev = NULL;
    while(curr != NULL){
        if(curr->jobid == jobid){
            if(prev == NULL){
                head = curr->next;
            } else {
                prev->next = curr->next;
                free(curr);
                return head;
            }
        }
        prev = curr;
        curr = curr->next;
    }
    return head;
}
//Function for the pool process to receive jobs from the main process using pipes.

jList* receive_job(int read_fd) {
    char buffer[256];
    while (1) {
        ssize_t bytesRead = read(read_fd, buffer, sizeof(buffer) - 1);
        if (bytesRead == -1) {
            perror("Error reading from pool");
            exit(1);
        } else if (bytesRead == 0) {
            return NULL;
        } else {
            buffer[bytesRead] = '\0';

            char **args = malloc(sizeof(char*) * 64);
            int i = 0;
            char *token = strtok(buffer, " \n\t");
            while (token != NULL && i < 63) {
                args[i++] = strdup(token);
                token = strtok(NULL, " \n\t");
            }
            args[i] = NULL;

            if (args[0] == NULL) {
                free(args);
                continue;
            }
            int jobid = atoi(args[0]);
            jList *node = createNode(args[1],&args[1]);
            node->jobid = jobid;

            return node;
        }
    }
}

//Data structure to hold the finished jobs.
jFinished* createFinishedNode(int jobid, int pid) {

    
    jFinished* newNode = (jFinished*)malloc(sizeof(jFinished));
    if (newNode == NULL) {
        printf("Memory allocation failed\n");
        exit(1);
    }
    newNode->jobid = jobid;
    newNode->pid = pid;
    newNode->next = NULL;
    return newNode;
}


//Method to add a finished job to the list of finished jobs.
jFinished* addFinishedJob(jFinished* head, int jobid, int pid) {
    jFinished* newNode = createFinishedNode(jobid, pid);
    if (head == NULL) {
        return newNode;
    }
    jFinished* current = head;
    while (current->next != NULL) {
        current = current->next;
    }
    current->next = newNode;
    return head;
}


//Will be invoked when a job is finished, and will move the job from the
//active job list to the finished job list. 

jList* moveToFinished(jList* joblist, jFinished** finishedList, int target_jobid, int pid){
    if (joblist == NULL) {
        return NULL;
    }
    
    jList* current = joblist;
    jList* prev = NULL;

    while (current != NULL && current->jobid != target_jobid) {
        prev = current;
        current = current->next;
    }

    if (current == NULL) {
        printf("Job ID %d not found in the job list.\n", target_jobid);
        return joblist;
    }

    if (prev == NULL) {
        joblist = current->next;
    } else {
        prev->next = current->next;
    }
    
    *finishedList = addFinishedJob(*finishedList, current->jobid, pid);
    free(current);
    return joblist;
}


void finalize_active_list(jFinished** finishedList, jFinished **activeList){
    jFinished *fin = *finishedList;

    while(fin != NULL){
        *activeList = remove_job_node(*activeList, fin->jobid);
        fin = fin->next;
    }

}

//prints the finished jobs. 
void printFinishedJobs(jFinished* head) {
    if (head == NULL) {
        printf("No finished jobs.\n");
        return;
    } else {
        jFinished* current = head;
        printf("Finished Jobs:\n");
        while (current != NULL) {
            printf("Job ID: %d | PID: %d \n", current->jobid, current->pid);
            current = current->next;
        }
    }
}

void print_pools() {
    printf("Active Pools:\n");
    for (int i = 0; i < pool_count; i++) {
        printf("Pool ID: %d | PID: %d | Job Count: %d | Capacity: %d\n", i, pool_table[i].pid, pool_table[i].job_count, pool_table[i].capacity);
    }
}


//main gear of the program, executes the jobs includes in the job list.
//For each job, a child process is created to execute the command with the output
//redirected to a file in the output directory. The filename includes the jobid, the pid of the child process and the submission time of the job.

void execute_job_list(jList** head,jFinished** finishedList, char* output_dir){
    if (*head == NULL) {
        printf("Job list is empty.\n");
        return;
    }

    jList* current = *head;
    while (current != NULL) {
        jList* next_job = current->next; // Store as to not break after removing it and adding it to the finished list.

        pid_t pid = fork();
        if (pid < 0) {
            perror("Fork failed");
            exit(1);
        } else if (pid == 0) {
            //format the time string for the filename.
            char time_buffer[20];
            struct tm *tm_info = localtime(&current->submission_time);
            strftime(time_buffer, sizeof(time_buffer), "%Y%m%d_%H%M%S", tm_info);


            char filename[64];
            snprintf(filename, sizeof(filename), "%s/outputs_%d_%d_%s.txt", output_dir, getpid(), current->jobid, time_buffer);

            //Redirect stdout and stderr to the output file.
            int fd = open(filename, O_WRONLY | O_CREAT | O_TRUNC, 0644);
            if (fd == -1) {
                perror("Failed to open output file");
                exit(1);
            }
            
            dup2(fd, STDOUT_FILENO);
            dup2(fd, STDERR_FILENO);
            close(fd);



            execvp(current->command, current->args);
            perror("Execution failed");
            exit(1);
        } else {
            int status;
            waitpid(pid, &status, 0);
            *head = moveToFinished(*head, finishedList, current->jobid, pid);
        }
        
        current = next_job;

        }
    }



void* job_listener(void *args) {
    (void)args; // Silence unused parameter warning
    while(1) {
        // Blocks here waiting for data from coordinator
        jList* new_job = receive_job(worker_read_fd); 
        if (new_job == NULL) break;

        pthread_mutex_lock(&queue_mutex);
        
        // Append to the tail of the local queue
        if (job_queue == NULL) {
            job_queue = new_job;
        } else {
            jList* tmp = job_queue;
            while(tmp->next != NULL) tmp = tmp->next;
            tmp->next = new_job;
        }

        // IMPORTANT: Signal the worker thread to wake up
        pthread_cond_signal(&queue_cond); 
        pthread_mutex_unlock(&queue_mutex);
    }
    return NULL;
}

//Executes the command, and then sends info back into the coordinator.
//Utilizes threads in order to have a listener and worker part to work concurrently and update the job_queue in real time.
//Utilizes locks in order to prevent race conditions and achieve synchornization (thanks mr atlidakis this is for you.)
void pool_worker(int read_fd, int write_fd) {
    worker_read_fd = read_fd;
    jFinished* local_finished = NULL;
    pthread_t tid;

    if (pthread_create(&tid, NULL, job_listener, NULL) != 0) {
        perror("pthread_create");
        exit(1);
    }

    while(1) {
        pthread_mutex_lock(&queue_mutex);
        
        while (job_queue == NULL) {
            pthread_cond_wait(&queue_cond, &queue_mutex);
        }

        jList* job_to_run = job_queue;

        int active_jobid = job_to_run->jobid;
        job_queue = job_queue->next;
        job_to_run->next = NULL;
    
        pthread_mutex_unlock(&queue_mutex);


        int active_prefix = -1;
        write(write_fd, &active_prefix, sizeof(int));
        write(write_fd, &active_jobid, sizeof(int));

        execute_job_list(&job_to_run, &local_finished, "outputs");

        jFinished *last = local_finished;
        while(last && last->next != NULL) last = last->next;

        if (last) {
            // Write results back to coordinator
            write(write_fd, &last->jobid, sizeof(int));
            write(write_fd, &last->pid, sizeof(int));
        }
    }
}

//sends a job to the pool via a pipe.
void send_job(int write_fd, char *command, char **args, int jobid){
    char buffer[256];
    int offset = 0;

    offset += snprintf(buffer + offset, sizeof(buffer) - offset, "%d %s", jobid, command);

    for(int i = 1 ; args[i] != NULL; i++){
        offset += snprintf(buffer + offset, sizeof(buffer) - offset, " %s", args[i]);
    }
    write(write_fd,buffer,offset);
}

//Function to spawn a new pool.
//Creates two pipes for communication between the main process and the pool process, in order for the main process to send jobs and receive finished jobs.
int spawn_pool(int cap) {
    if (pool_count >= MAX_POOLS) {
        printf("Maximum pool limit reached.\n");
        return -1;
    }

    int write_to_pool[2];
    int read_from_pool[2];

    if (pipe(write_to_pool) == -1 || pipe(read_from_pool) == -1) {
        perror("Pipe creation failed.");
        return -1;
    }

    pid_t pid = fork();
    if (pid < 0) {
        perror("Fork failed.");
        return -1;
    } else if (pid == 0) {
        
        close (write_to_pool[1]);
        close (read_from_pool[0]);
        pool_worker(write_to_pool[0],read_from_pool[1]);
        exit(0);
    } else {
        close(write_to_pool[0]);
        close(read_from_pool[1]);

        int pool_id = pool_count++;
        pool_table[pool_id].pid = pid;
        pool_table[pool_id].write_fd = write_to_pool[1];
        pool_table[pool_id].read_fd = read_from_pool[0];
        pool_table[pool_id].job_count = 0;
        pool_table[pool_id].capacity = cap;

        return pool_id;
    }

    }

//Function to either find a pool to submit the job or spawn one. 
int find_available_pool(int cap){
    if(pool_count == 0){
        return spawn_pool(cap);
    }

    for(int i = 0 ; i < pool_count ; i++){
        if(pool_table[i].job_count < cap){
            return i;
        }
    }
    
    return spawn_pool(cap);
}

//function to submit jobs to pools and add them to a queued list. 
void submit_job(char *command, char **args, int cap, jFinished **queued){

    int pool_id = find_available_pool(cap);
    if(pool_id == -1){
        perror("Pool not found.");
        return;
    }
    int jobid = jobid_counter++;
    
    *queued = addFinishedJob(*queued,jobid, 0);

    send_job(pool_table[pool_id].write_fd, command, args,jobid);
    pool_table[pool_id].job_count++;


}


//function to accept finished jobs and add them to the finished list. 
void read_finished_jobs(jFinished **finishedList, jFinished **active_jobs, jFinished **queued){
    fd_set readfds;
    FD_ZERO(&readfds);

    int maxfd = 0;
    for(int i = 0; i < pool_count; i++){
        FD_SET(pool_table[i].read_fd, &readfds);
        if(pool_table[i].read_fd > maxfd)
            maxfd = pool_table[i].read_fd;
    }

    struct timeval tv = {0,0};
    if(select(maxfd + 1, &readfds, NULL, NULL, &tv) == -1){
        perror("select");
        return;
    }

    for(int i = 0; i < pool_count; i++){
        if(FD_ISSET(pool_table[i].read_fd, &readfds)){
            int first_val;
            // Read the first integer to check for the prefix
            if (read(pool_table[i].read_fd, &first_val, sizeof(int)) > 0) {
                int second_val;
                read(pool_table[i].read_fd, &second_val, sizeof(int));

                if (first_val == -1) {
                    // Prefix detected: second_val is the ID of a job that just started
                    *active_jobs = addFinishedJob(*active_jobs, second_val, 0); 
                    *queued = remove_job_node(*queued, second_val);
                } else {
                    // Standard logic: first_val is jobid, second_val is pid
                    pool_table[i].job_count--;
                    *finishedList = addFinishedJob(*finishedList, first_val, second_val);
                    
                    // Optional: You should implement a helper to remove first_val 
                    // from activeList here so the list doesn't grow indefinitely.
                }
            }
        }
    }
}



