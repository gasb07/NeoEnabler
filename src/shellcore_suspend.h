/* GPL-3.0-only. Confirm our own stop before patching; never resume a prior stop. */
#pragma once
static int shellcore_state(pid_t pid){
 int mib[]={CTL_KERN,KERN_PROC,KERN_PROC_PROC,0};size_t n=0;
 if(sysctl(mib,4,NULL,&n,NULL,0)||!n||n>32*1024*1024)return -1;
 n+=16*sizeof(struct kinfo_proc);unsigned char *bytes=malloc(n);if(!bytes)return -1;
 int state=-1;
 if(!sysctl(mib,4,bytes,&n,NULL,0)){
  for(size_t off=0;off+sizeof(struct kinfo_proc)<=n;){
   struct kinfo_proc *k=(void*)(bytes+off);
   if(k->ki_structsize<(int)sizeof *k||(size_t)k->ki_structsize>n-off)break;
   if(k->ki_pid==pid&&!strncmp(k->ki_comm,"SceShellCore",sizeof k->ki_comm)){
    state=(unsigned char)k->ki_stat;break;
   }
   off+=(size_t)k->ki_structsize;
  }
 }
 free(bytes);return state;
}
static int shellcore_stop(pid_t pid,int *stopped){
 int state=shellcore_state(pid);if(state<0||state==4||kill(pid,SIGSTOP))return -1;
 for(int i=0;i<100;i++){if(shellcore_state(pid)==4){*stopped=1;return 0;}usleep(1000);}
 if(kill(pid,SIGCONT)){*stopped=1;return -2;}return -1;
}
static int shellcore_resume(pid_t pid,int *stopped){
 if(!*stopped)return 0;
 if(kill(pid,SIGCONT))return -1;
 *stopped=0;return 0;
}
