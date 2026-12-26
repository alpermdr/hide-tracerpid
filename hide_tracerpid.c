
#include <linux/kprobes.h>
#include <linux/kernel.h>
#include <linux/module.h>
#include <linux/sysctl.h>
#include <linux/mutex.h>
#include <linux/string.h>
#include <linux/sched.h>
#include <linux/slab.h>
#include <linux/uaccess.h>
#include <linux/version.h>
#include <linux/ptrace.h>

MODULE_LICENSE("GPL");
MODULE_DESCRIPTION("Hide TracerPid via kretprobe");
MODULE_AUTHOR("tfoldi");

#define MAX_TARGET_PROCS     16
#define TARGET_PROC_NAME_LEN 16
#define HIDE_PIDS_BUF_LEN    256

static char hide_pids[HIDE_PIDS_BUF_LEN];
static char *hide_pids_array[MAX_TARGET_PROCS];
static int hide_pids_count = 0;
static DEFINE_MUTEX(hide_pids_lock);

static void parse_hide_pids(void)
{
    char *str, *token;
    int i;

    mutex_lock(&hide_pids_lock);

    for (i = 0; i < hide_pids_count; i++) {
        kfree(hide_pids_array[i]);
        hide_pids_array[i] = NULL;
    }
    hide_pids_count = 0;

    str = kstrdup(hide_pids, GFP_KERNEL);
    if (!str) {
        mutex_unlock(&hide_pids_lock);
        return;
    }

    for (i = 0; i < MAX_TARGET_PROCS; i++) {
        token = strsep(&str, ",");
        if (!token)
            break;
        token = strim(token);
        if (strlen(token) == 0)
            continue;
        if (strlen(token) >= TARGET_PROC_NAME_LEN) {
            pr_warn("hide_tracerpid: process name too long: %s\n", token);
            continue;
        }
        hide_pids_array[hide_pids_count] = kstrdup(token, GFP_KERNEL);
        if (!hide_pids_array[hide_pids_count]) {
            pr_err("hide_tracerpid: allocation failed\n");
            break;
        }
        hide_pids_count++;
    }

    kfree(str);
    mutex_unlock(&hide_pids_lock);
}

struct pid_status_data {
    struct task_struct *task;
    unsigned int backup_ptrace;
    bool should_hide;
};

static int proc_pid_status_entry(struct kretprobe_instance *ri,
                                 struct pt_regs *regs)
{
    struct pid_status_data *data = (void *)ri->data;
    struct task_struct *task;
    int i;

    data->task          = NULL;
    data->should_hide   = false;
    data->backup_ptrace = 0;

    if (!READ_ONCE(hide_pids_count))
        return 0;

#if defined(CONFIG_X86_64)
    task = (struct task_struct *)regs->cx;
#elif defined(CONFIG_ARM64)
    task = (struct task_struct *)regs->regs[3];
#else
    return 0;
#endif

    if (!task)
        return 0;

    mutex_lock(&hide_pids_lock);
    for (i = 0; i < hide_pids_count; i++) {
        if (strcmp(task->comm, hide_pids_array[i]) == 0) {
            data->task          = task;
            data->backup_ptrace = READ_ONCE(task->ptrace);
            WRITE_ONCE(task->ptrace, 0);
            data->should_hide   = true;
            pr_info("hide_tracerpid: hiding TracerPid for %s (pid %d)\n",
                    task->comm, task->pid);
            break;
        }
    }
    mutex_unlock(&hide_pids_lock);

    return 0;
}

static int proc_pid_status_ret(struct kretprobe_instance *ri,
                               struct pt_regs *regs)
{
    struct pid_status_data *data = (void *)ri->data;

    if (data->should_hide && data->task) {

        if (READ_ONCE(data->task->ptrace) == 0)
            WRITE_ONCE(data->task->ptrace, data->backup_ptrace);
    }

    return 0;
}

static struct kretprobe krp_proc_pid_status = {
    .kp.symbol_name = "proc_pid_status",
    .entry_handler  = proc_pid_status_entry,
    .handler        = proc_pid_status_ret,
    .data_size      = sizeof(struct pid_status_data),
    .maxactive      = 128,
};

static int hide_pids_proc_handler(const struct ctl_table *table, int write,
                                  void *buffer, size_t *lenp, loff_t *ppos)
{
    int ret = proc_dostring(table, write, buffer, lenp, ppos);
    if (ret == 0 && write) {
        parse_hide_pids();
        pr_info("hide_tracerpid: hide_pids updated: %s\n", hide_pids);
    }
    return ret;
}

static struct ctl_table hide_tracerpid_table[] = {
    {
        .procname     = "hide_pids",
        .data         = hide_pids,
        .maxlen       = sizeof(hide_pids),
        .mode         = 0644,
        .proc_handler = hide_pids_proc_handler,
    },
#if LINUX_VERSION_CODE < KERNEL_VERSION(6, 8, 0)
    {}
#endif
};

static struct ctl_table_header *hide_tracerpid_sysctl_header;

static int __init hide_tracerpid_init(void)
{
    int err;

    err = register_kretprobe(&krp_proc_pid_status);
    if (err) {
        pr_err("hide_tracerpid: register_kretprobe failed: %d\n", err);
        return err;
    }

#if LINUX_VERSION_CODE >= KERNEL_VERSION(6, 8, 0)
    hide_tracerpid_sysctl_header = register_sysctl_sz("hide_tracerpid",
                                                      hide_tracerpid_table,
                                                      ARRAY_SIZE(hide_tracerpid_table));
#else
    hide_tracerpid_sysctl_header = register_sysctl("hide_tracerpid",
                                                   hide_tracerpid_table);
#endif

    if (!hide_tracerpid_sysctl_header) {
        pr_err("hide_tracerpid: register_sysctl failed\n");
        unregister_kretprobe(&krp_proc_pid_status);
        return -ENOMEM;
    }

    hide_pids[0] = '\0';

    pr_info("hide_tracerpid: module loaded (kretprobe on proc_pid_status)\n");
    return 0;
}
module_init(hide_tracerpid_init);

static void __exit hide_tracerpid_exit(void)
{
    unregister_kretprobe(&krp_proc_pid_status);
    if (hide_tracerpid_sysctl_header)
        unregister_sysctl_table(hide_tracerpid_sysctl_header);
    pr_info("hide_tracerpid: module unloaded\n");
}
module_exit(hide_tracerpid_exit);
