#include "sig.h"

static const int kSigBufSize   = 4;
static const int kSigBlockSize = 128;

static void send_sig_data(signal_t *sig, void *data, int size);

void start_sender(signal_t *sig, sem_t *sem, buffer_t *buffer){
    int input_fd = open(source, O_RDONLY | O_CREAT, 0644);
    if (input_fd == -1) return;

    union sigval file_size;
    struct stat st;
    

    if (fstat(input_fd, &st) == -1) {
        perror("fstat");
        close(input_fd);
        return;
    }
    file_size.sival_int = st.st_size;
    sigqueue(sig->dest, sig->sig, file_size);

    while (buffer->actions->write_in_buffer(buffer, input_fd)){
        char *current_pos = buffer->buffer;

        while (buffer->size != 0){
            sem->sem_ops->wait_writer(sem);

            for (int sig_num = 0; sig_num < kSigBlockSize && buffer->size != 0; sig_num++){
                if (buffer->size < kSigBufSize){
                    union sigval sv;
                    send_sig_data(sig, current_pos, buffer->size);
                    buffer->size = 0;
                    break;
                }
                else {
                    send_sig_data(sig, current_pos, kSigBufSize);
                    buffer->size -= kSigBufSize;
                    current_pos  += kSigBufSize;
                }
            }
            sem->sem_ops->open_reader(sem);
        }
    }

    close(input_fd);
}

void start_receiver(signal_t *sig, sem_t *sem, buffer_t *buffer){
    int output_fd = open(destination, O_WRONLY | O_CREAT, 0644);
    if (output_fd == -1) return;

    buffer->size     = 0;
    int sig_buf_size = 0;
    int received_sig;

    siginfo_t info;

    do {
        received_sig = sigwaitinfo(sig->mask, &info);
    } while (received_sig == -1 && errno == EINTR);
    int size = info.si_value.sival_int;

    while (size){
        sem->sem_ops->wait_reader(sem);

        for (int sig_num = 0; sig_num < kSigBlockSize && size > 0; sig_num++){ //TODO size

            do {
                received_sig = sigwaitinfo(sig->mask, &info);
            } while (received_sig == -1 && errno == EINTR);
            sig_buf_size = size < 4 ? size : 4;


            if (buffer->size + sig_buf_size > buffer->max_size) {
                buffer->actions->read_from_buffer(buffer, output_fd);
                buffer->size = 0;
            }

            memcpy(buffer->buffer + buffer->size,  &info.si_value, sig_buf_size);
            buffer->size += sig_buf_size;

            size -= sig_buf_size;
        }

        sem->sem_ops->open_writer(sem);
    }

    if (buffer->size > 0){
        buffer->actions->read_from_buffer(buffer, output_fd);
    }
    close(output_fd);
}


void send_sig_data(signal_t *sig, void *data, int size){
    union sigval sv;

    memcpy(&sv, data, size);
    sigqueue(sig->dest, sig->sig, sv);
}

signal_t *create_sig(pid_t dest_pid){
    signal_t *new_sig = malloc(sizeof(signal_t));

    new_sig->dest    = dest_pid;

    new_sig->sig    = SIGRTMIN;


    new_sig->mask = malloc(sizeof(sigset_t));

    sigemptyset(new_sig->mask);
    sigaddset(new_sig->mask, new_sig->sig);

    if (sigprocmask(SIG_BLOCK, new_sig->mask, NULL) == -1) {
        perror("sigprocmask error");
    }
    
    return new_sig;
}

void destroy_sig(signal_t *sig){
    free(sig->mask);
    free(sig);
}