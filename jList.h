#ifndef JLIST_H
#define JLIST_H

#include <sys/types.h>
#include <time.h>

#define MAX_POOLS 20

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

extern pool pool_table[MAX_POOLS];
extern int  pool_count;

jList*     createNode(char *command, char **args);
jList*     receive_job(int read_fd);
jList*     moveToFinished(jList *joblist, jFinished **finishedList, int target_jobid, int pid);
jFinished* createFinishedNode(int jobid, int pid);
jFinished* addFinishedJob(jFinished *head, int jobid, int pid);
void       printFinishedJobs(jFinished *head);
void       print_pools(void);
void       execute_job_list(jList *head, jFinished **finishedList, char *output_dir);
void       pool_worker(int read_fd, int write_fd);
void       send_job(int write_fd, char *command, char **args, int  jobid);
int        spawn_pool(int cap);
int        find_available_pool(int cap);
void       submit_job(char *command, char **args, int cap, jFinished** queued);
void       read_finished_jobs(jFinished **finishedList, jFinished **active_list, jFinished **queued);
void       finalize_active_list(jFinished** finishedList, jFinished **active_list);

#endif