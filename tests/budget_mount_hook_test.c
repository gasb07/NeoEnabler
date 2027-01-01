/* Offline production-header hook lifecycle tests. No console or network. */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <sys/types.h>
#include <signal.h>
#include "step_shim_data.h"
#define CTL_KERN 1
#define KERN_PROC 14
#define KERN_PROC_PID 1
#define KERN_PROC_PROC 8
struct kinfo_proc {int ki_structsize;pid_t ki_pid;char ki_stat;char ki_comm[20];};
typedef struct {uint64_t mapbase,mapsize,textsize,eh_frame_hdr;} dynlib_obj_t;
#define MAIN_BASE 0x10000000ULL
#define LIB_BASE 0x20000000ULL
#define WRAPPER_OFFSET 0x40000u
static uint64_t export_address;
static uint64_t main_base;
static unsigned char main_memory[0x2100000],lib_memory[0x50000];
static int state,permission,stop_count,continue_count,continue_fail,continue_fail_at,stop_timeout;
static int active_at_stop,writes,readback_fail,pending_readback,cave_write_fail,change_on_stop,call_write_failures;
static uint64_t call_address,cave_address;
static unsigned slot_size;
static unsigned char *at(uint64_t a,size_t n){
 if(a>=MAIN_BASE&&a-MAIN_BASE<=sizeof main_memory&&n<=sizeof main_memory-(a-MAIN_BASE))return main_memory+(a-MAIN_BASE);
 if(a>=LIB_BASE&&a-LIB_BASE<=sizeof lib_memory&&n<=sizeof lib_memory-(a-LIB_BASE))return lib_memory+(a-LIB_BASE);
 assert(!"mock address outside mapped images");return NULL;
}
static int find_proc(const char *s){assert(!strcmp(s,"SceShellCore"));return 42;}
static int kernel_dynlib_obj(pid_t p,uint32_t h,dynlib_obj_t *o){assert(p==42);o->mapbase=h?LIB_BASE:main_base;o->mapsize=h?sizeof lib_memory:sizeof main_memory;return 0;}
static int kernel_dynlib_handle(pid_t p,const char*s,uint32_t*h){assert(p==42&&!strcmp(s,"libkernel_sys.sprx"));*h=1;return 0;}
static intptr_t kernel_dynlib_dlsym(pid_t p,uint32_t h,const char*name){assert(p==42&&h==1&&!strcmp(name,"sceKernelBeginAppMount2"));return (intptr_t)export_address;}
static int kernel_proc_copyout(pid_t p,uint64_t a,void*b,size_t n){assert(p==42);if(pending_readback&&a==call_address&&n==5){pending_readback=0;return -1;}memcpy(b,at(a,n),n);return 0;}
static int kernel_proc_copyin(pid_t p,const void*b,uint64_t a,size_t n){
 assert(p==42);if(n==5||n==slot_size||a==cave_address+MS_WAIT_CYCLES)assert(state==4);writes++;
 if(call_write_failures&&a==call_address&&n==5){call_write_failures--;memcpy(at(a,n),b,2);return -1;}
 if(cave_write_fail&&a==cave_address&&n==slot_size){cave_write_fail=0;memcpy(at(a,n),b,n/2);return -1;}
 memcpy(at(a,n),b,n);
 if(readback_fail&&a==call_address&&n==5){readback_fail=0;pending_readback=1;}
 return 0;
}
static int kernel_get_vmem_protection(pid_t p,uint64_t a,size_t n){assert(p==42&&!(a&0x3fff)&&n==0x4000);return permission;}
static int mock_sysctl(const int*m,unsigned n,void*b,size_t*z,const void*v,size_t l){
 assert(n==4&&m[2]==KERN_PROC_PROC&&m[3]==0&&!v&&!l);
 if(!b){*z=sizeof(struct kinfo_proc);return 0;}
 assert(*z>=sizeof(struct kinfo_proc));
 struct kinfo_proc k={.ki_structsize=sizeof k,.ki_pid=42,.ki_stat=(char)state};
 strcpy(k.ki_comm,"SceShellCore");memcpy(b,&k,sizeof k);*z=sizeof k;return 0;
}
static int mock_kill(pid_t p,int sig){assert(p==42);if(sig==SIGSTOP){stop_count++;if(active_at_stop&&stop_count==active_at_stop){uint32_t x=1;memcpy(at(cave_address+MS_ACTIVE,4),&x,4);}if(!stop_timeout)state=4;if(change_on_stop){uint32_t x=1;memcpy(at(cave_address+change_on_stop,4),&x,4);}return 0;}assert(sig==SIGCONT);continue_count++;if(continue_fail||continue_count==continue_fail_at)return -1;state=2;return 0;}
static int mock_usleep(unsigned u){(void)u;return 0;}
#define sysctl mock_sysctl
#define kill mock_kill
#define usleep mock_usleep
#include "../src/budget_mount_hook.h"
static void reset(uint32_t fw){
 memset(&bm,0,sizeof bm);bm_reuse_allowed=0;bm_reuse_slot=0;memset(main_memory,0,sizeof main_memory);memset(lib_memory,0,sizeof lib_memory);
 state=2;permission=7;stop_count=continue_count=continue_fail=continue_fail_at=stop_timeout=writes=readback_fail=pending_readback=cave_write_fail=change_on_stop=call_write_failures=active_at_stop=0;
 main_base=MAIN_BASE;
 const bm_profile*p=bm_find(fw);assert(p);call_address=MAIN_BASE+p->call;slot_size=p->slot_size;
 cave_address=MAIN_BASE+p->cave+((p->end-p->cave)/slot_size-1)*slot_size; /* the hook takes the last free slot */
 unsigned char pro[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x81,0xec,0xe8,0x18,0,0};
 unsigned char wrapper[sizeof pro];memcpy(wrapper,pro,sizeof pro);
 memcpy(wrapper+16,&p->wrapper_stack,4);memcpy(pro+16,&p->function_stack,4);
 unsigned char aligned[]={0x55,0x48,0x89,0xe5,0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x53,0x48,0x83,0xe4,0xe0,0x48,0x81,0xec,0,0,0,0};
 memcpy(aligned+20,&p->function_stack,4);
 memcpy(at(MAIN_BASE+p->function,p->function_stack==0x1900?sizeof aligned:sizeof pro),p->function_stack==0x1900?aligned:pro,p->function_stack==0x1900?sizeof aligned:sizeof pro);
 memcpy(at(call_address,5),p->call_bytes,5);memcpy(at(MAIN_BASE+p->import_,6),p->stub,6);
 export_address=LIB_BASE+WRAPPER_OFFSET;uint64_t target=export_address;memcpy(at(MAIN_BASE+p->got,8),&target,8);memcpy(at(target,sizeof wrapper),wrapper,sizeof wrapper);
}
static void field(unsigned off,uint32_t value){assert(!bm_field(off,value));}
int main(void){
 assert(sizeof bm_profiles/sizeof bm_profiles[0]==65);
 for(unsigned i=0;i<sizeof bm_profiles/sizeof bm_profiles[0];i++){
  uint32_t fw=bm_profiles[i].fw;const bm_profile*p=&bm_profiles[i];
  reset(fw);assert(!bm_install(fw,123456));assert(bm.attached&&!bm.fatal&&state==2&&stop_count==1&&continue_count==1);assert(!memcmp(at(call_address,5),bm.redirect,5));
  bm_mailbox mail;assert(!bm_mail(&mail)&&!mail.enabled&&!mail.active);field(MS_ENABLED,1);assert(!bm_command(1,9));assert(!bm_mail(&mail)&&mail.response_seq==9&&mail.command==1);
  field(MS_GATE,1);assert(bm_remove()==-1&&bm.attached);field(MS_GATE,0);field(MS_DIRTY,1);assert(bm_remove()==-1&&bm.attached);field(MS_DIRTY,0);
  assert(!bm_remove()&&!bm.attached&&state==2);assert(!memcmp(at(call_address,5),p->call_bytes,5));
  for(size_t z=0;z<slot_size;z++)assert(!at(cave_address,slot_size)[z]); /* Quit clears its slot */
  assert(!bm_install(fw,123456)&&bm.cave==cave_address);assert(!bm_remove());
  /* A thread still inside the shim after the restore keeps the slot as retained code. */
  reset(fw);assert(!bm_install(fw,1));stop_count=0;active_at_stop=2;assert(!bm_remove()&&!bm.attached&&state==2&&stop_count==2);
  active_at_stop=0;assert(!memcmp(at(cave_address,MS_ORIGINAL),step_code,MS_ORIGINAL));
  {uint32_t z=0;memcpy(at(cave_address+MS_ACTIVE,4),&z,4);}
  if(p->end-p->cave>=2*slot_size){assert(!bm_install(fw,1)&&bm.cave==cave_address-slot_size);assert(!bm_remove());}
  else assert(bm_install(fw,1)==-4); /* never reuse retained code */
  reset(fw);at(call_address,5)[0]^=1;assert(bm_install(fw,1)==-4&&!writes&&!stop_count);
  assert(strstr(bm.failure,"BeginAppMount2 call")&&bm.check_address==call_address);
  reset(fw);at(MAIN_BASE+p->got,8)[0]^=1;assert(bm_install(fw,1)==-4&&!writes);
  assert(strstr(bm.failure,"GOT target differs")&&bm.check_address==MAIN_BASE+p->got);
  reset(fw);at(MAIN_BASE+p->function,20)[0]^=1;assert(bm_install(fw,1)==-4&&!writes);
  reset(fw);at(LIB_BASE+WRAPPER_OFFSET,20)[0]^=1;assert(bm_install(fw,1)==-4&&!writes);
  reset(fw);export_address=0;assert(bm_install(fw,1)==-1&&!writes&&!stop_count);
  reset(fw);export_address=MAIN_BASE;assert(bm_install(fw,1)==-1&&!writes&&!stop_count);
  reset(fw);export_address=LIB_BASE+sizeof lib_memory-19;assert(bm_install(fw,1)==-1&&!writes&&!stop_count);
  reset(fw);main_base=UINT64_MAX-1024;assert(bm_install(fw,1)==-1&&!writes&&!stop_count);
  reset(fw);at(MAIN_BASE+p->function,20)[16]^=0x10;assert(bm_install(fw,1)==-4&&!writes);
  reset(fw);at(LIB_BASE+WRAPPER_OFFSET,20)[16]^=0x10;assert(bm_install(fw,1)==-4&&!writes);
  reset(fw);permission=5;assert(bm_install(fw,1)==-4&&!writes);
  assert(strstr(bm.failure,"protection 5")&&bm.check_address==(call_address&~0x3fffULL));
  /* ps-patch-system makes the pages writable later: the same process can install then. */
  assert(!bm.fatal&&!stop_count);permission=7;assert(!bm_install(fw,1)&&bm.attached&&!bm.failure[0]&&stop_count==1&&state==2);
  /* Other code before our reserved pool must not block installation or be
   * overwritten. Reproduce the observed 13.60 prefix, and a dense prefix. */
  reset(fw);size_t prefix_size=p->cave-p->padding;
  unsigned char prefix[0x4000];assert(prefix_size<=sizeof prefix);
  memset(prefix,0xcc,prefix_size);memcpy(at(MAIN_BASE+p->padding,prefix_size),prefix,prefix_size);
  assert(!bm_install(fw,1)&&bm.attached);
  assert(!memcmp(at(MAIN_BASE+p->padding,prefix_size),prefix,prefix_size));
  assert(!bm_remove());assert(!memcmp(at(MAIN_BASE+p->padding,prefix_size),prefix,prefix_size));
  if(fw==0x13600000){
   reset(fw);
   const unsigned char observed[]={0x66,0x90,0x53,0x41,0x54,0x49,0x89,0xf4,0x57,0x56,0x52,0x51,0x41,0x50,0x41,0x51,0x48,0x83,0xec,8,0xbf,1,0,0,0,0xe8,0x82,0,0,0,0x48,0x83};
   memcpy(at(MAIN_BASE+0x1962700,sizeof observed),observed,sizeof observed);
   assert(!bm_install(fw,1)&&bm.attached);
   assert(!memcmp(at(MAIN_BASE+0x1962700,sizeof observed),observed,sizeof observed));
   assert(!bm_remove());
  }
  /* A slot taken by another payload (unknown nonzero data) is skipped, never overwritten: the hook takes the last
     free slot. Only when every slot of the pool is taken does the install fail, and then before any write. */
  for(uint32_t slot=p->cave;slot+slot_size<=p->end;slot+=slot_size){
   reset(fw);unsigned char other[1024];memset(other,0xcc,slot_size);memcpy(at(MAIN_BASE+slot,slot_size),other,slot_size);
   uint32_t free_slot=0;
   for(uint32_t s=p->cave;s+slot_size<=p->end;s+=slot_size)if(s!=slot)free_slot=s;
   if(free_slot){
    assert(!bm_install(fw,1)&&bm.attached&&bm.cave==MAIN_BASE+free_slot);
    assert(!bm_remove());
   }else assert(bm_install(fw,1)==-4&&!writes&&!stop_count&&strstr(bm.failure,"No free launch-hook slot"));
   assert(!memcmp(at(MAIN_BASE+slot,slot_size),other,slot_size));
  }
  reset(fw);for(uint32_t slot=p->cave;slot+slot_size<=p->end;slot+=slot_size)at(MAIN_BASE+slot,slot_size)[slot_size-1]=1;
  assert(bm_install(fw,1)==-4&&!writes&&!stop_count&&strstr(bm.failure,"No free launch-hook slot"));
  /* Killing the payload without Quit (rest mode): an idle armed orphan of ours is disarmed, the call restored and a
     fresh slot used; the orphan stays as a retained slot. */
  reset(fw);assert(!bm_install(fw,1));field(MS_ENABLED,1);
  memset(&bm,0,sizeof bm);writes=stop_count=continue_count=0;
  if(p->end-p->cave>=2*slot_size){
   assert(!bm_install(fw,1)&&bm.recovered&&bm.attached&&state==2&&stop_count==2&&continue_count==2);
   assert(bm.cave==cave_address-slot_size&&!memcmp(at(call_address,5),bm.redirect,5));
  }else assert(bm_install(fw,1)==-4&&bm.recovered&&!bm.attached);
  {uint32_t v;memcpy(&v,at(cave_address+MS_ENABLED,4),4);assert(!v);}
  assert(!bm_remove()&&!memcmp(at(call_address,5),p->call_bytes,5));
  /* Previous run confirmed gone: the idle orphan's slot is reused in place (same redirect, same code, cleared mailbox,
     new cycles) instead of spending a fresh slot. */
  reset(fw);assert(!bm_install(fw,1));field(MS_ENABLED,1);field(MS_SEQ,7);
  {unsigned char redirect[5];memcpy(redirect,bm.redirect,5);uint64_t old_cave=bm.cave;
   memset(&bm,0,sizeof bm);writes=stop_count=continue_count=0;bm_reuse_allowed=1;
   assert(!bm_install(fw,999)&&bm.attached&&bm.recovered==2&&bm.cave==old_cave&&state==2&&stop_count==1&&continue_count==1&&writes==1);
   assert(!memcmp(at(call_address,5),redirect,5)&&!memcmp(bm.redirect,redirect,5));
   uint32_t v;uint64_t c;memcpy(&v,at(old_cave+MS_ENABLED,4),4);assert(!v);memcpy(&v,at(old_cave+MS_SEQ,4),4);assert(!v);
   memcpy(&c,at(old_cave+MS_WAIT_CYCLES,8),8);assert(c==999);assert(!memcmp(at(old_cave,MS_ORIGINAL),step_code,MS_ORIGINAL));
   if(p->end-p->cave>=2*slot_size)for(size_t z=0;z<slot_size;z++)assert(!at(cave_address-slot_size,slot_size)[z]);           /* no fresh slot used */
   assert(!bm_remove()&&!memcmp(at(call_address,5),p->call_bytes,5));}
  /* Recovery must apply the same ABI/permission guards as a new installation,
     and recheck immutable code under SIGSTOP before changing the mailbox. */
  for(int guard=0;guard<6;guard++){
   reset(fw);assert(!bm_install(fw,1));field(MS_ENABLED,1);
   switch(guard){
    case 0:at(MAIN_BASE+p->function,20)[16]^=0x10;break;
    case 1:at(MAIN_BASE+p->got,8)[0]^=1;break;
    case 2:at(LIB_BASE+WRAPPER_OFFSET,20)[16]^=0x10;break;
    case 3:permission=5;break;
    case 4:at(cave_address,slot_size)[slot_size-1]=1;break;
    case 5:change_on_stop=1;break;
   }
   unsigned char redirect[5];memcpy(redirect,bm.redirect,5);
   memset(&bm,0,sizeof bm);writes=stop_count=continue_count=0;bm_reuse_allowed=1;
   assert(bm_install(fw,1)==-4&&!writes&&!bm.attached&&state==2);
   assert(!memcmp(at(call_address,5),redirect,5));
  }
  /* A slot that Quit could not clear: the previous run's retained slot is reused when that run is gone and it is the slot it recorded;
     otherwise (not allowed, or another slot) a fresh slot is used as before. */
  for(int mode=0;mode<3;mode++){
   reset(fw);assert(!bm_install(fw,1));stop_count=0;active_at_stop=2;assert(!bm_remove());active_at_stop=0;
   {uint32_t z=0;memcpy(at(cave_address+MS_ACTIVE,4),&z,4);}uint32_t used=(uint32_t)(bm.cave-MAIN_BASE);
   memset(&bm,0,sizeof bm);bm_reuse_allowed=mode!=0;bm_reuse_slot=mode==2?used-slot_size:used;
   int rc=bm_install(fw,5);
   if(mode==1){assert(!rc&&bm.attached&&bm.cave==MAIN_BASE+used);}
   else if(p->end-p->cave>=2*slot_size){assert(!rc&&bm.attached&&bm.cave==MAIN_BASE+used-slot_size);}
   else{assert(rc==-4&&!bm.attached);continue;}
   assert(!memcmp(at(call_address,5),bm.redirect,5));
   uint64_t c;memcpy(&c,at(bm.cave+MS_WAIT_CYCLES,8),8);assert(c==5);
   assert(!bm_remove());
  }
  /* Reuse allowed but the orphan is busy: still refused without writes to the call. */
  reset(fw);assert(!bm_install(fw,1));field(MS_ENABLED,1);field(MS_GATE,1);
  {unsigned char redirect[5];memcpy(redirect,bm.redirect,5);
   memset(&bm,0,sizeof bm);writes=stop_count=continue_count=0;bm_reuse_allowed=1;
   assert(bm_install(fw,1)==-4&&!writes&&!bm.attached&&strstr(bm.failure,"busy")&&!memcmp(at(call_address,5),redirect,5));}
  /* A busy orphan (in a call, holding the gate or with DATA dirty) is never touched. */
  {const unsigned busy[]={MS_ACTIVE,MS_GATE,MS_DIRTY};
   for(unsigned i=0;i<3;i++){
    reset(fw);assert(!bm_install(fw,1));field(MS_ENABLED,1);field(busy[i],1);
    unsigned char redirect[5];memcpy(redirect,bm.redirect,5);
    memset(&bm,0,sizeof bm);writes=stop_count=continue_count=0;
    assert(bm_install(fw,1)==-4&&!writes&&stop_count==1&&continue_count==1&&state==2&&!bm.attached);
    assert(strstr(bm.failure,"busy")&&!memcmp(at(call_address,5),redirect,5));
   }}
  /* A redirect that is not ours (outside the reservation or other code) is still refused without any write. */
  reset(fw);at(call_address,5)[1]^=0x40;assert(bm_install(fw,1)==-4&&!writes&&!stop_count&&strstr(bm.failure,"BeginAppMount2 call"));
  reset(fw);assert(!bm_install(fw,1));at(cave_address,1)[0]^=1;memset(&bm,0,sizeof bm);writes=stop_count=0;
  assert(bm_install(fw,1)==-4&&!writes&&!stop_count&&strstr(bm.failure,"BeginAppMount2 call"));
  reset(fw);readback_fail=1;assert(bm_install(fw,1)==-9&&!bm.attached&&state==2);assert(!memcmp(at(call_address,5),p->call_bytes,5));
  reset(fw);call_write_failures=2;assert(bm_install(fw,1)==-100&&bm.fatal&&state==2&&!bm.stopped);
  assert(bm_install(fw,1)==-101);
  reset(fw);assert(!bm_install(fw,1));call_write_failures=2;
  assert(bm_remove()==-100&&bm.fatal&&state==2&&!bm.stopped);
  assert(bm_remove()==-101);
  reset(fw);cave_write_fail=1;assert(bm_install(fw,1)==-8&&!bm.attached&&!bm.fatal&&state==2);for(size_t z=0;z<slot_size;z++)assert(!at(cave_address,slot_size)[z]);assert(!bm_install(fw,1));assert(!bm_remove());
  reset(fw);continue_fail=1;assert(bm_install(fw,1)==-101&&bm.fatal&&bm.stopped&&state==4);
  reset(fw);state=4;assert(bm_install(fw,1)==-6&&!writes&&!continue_count); /* do not resume another owner's stop */
  reset(fw);stop_timeout=1;assert(bm_install(fw,1)==-6&&!writes&&continue_count==1);
  reset(fw);assert(!bm_install(fw,1));field(MS_ENABLED,1);change_on_stop=MS_ACTIVE;assert(bm_remove()==-1&&bm.attached&&state==2);assert(!memcmp(at(call_address,5),bm.redirect,5));
  reset(fw);assert(!bm_install(fw,1));change_on_stop=MS_GATE;assert(bm_remove()==-1&&bm.attached&&state==2);
  reset(fw);assert(!bm_install(fw,1));change_on_stop=MS_DIRTY;assert(bm_remove()==-1&&bm.attached&&state==2);
  reset(fw);assert(!bm_install(fw,1));continue_fail=1;assert(bm_remove()==-101&&bm.fatal&&bm.stopped);
  reset(fw);assert(!bm_install(fw,1));continue_fail_at=continue_count+1;
  assert(bm_remove()==-101&&bm.fatal&&bm.stopped&&!bm.attached); /* propagate detach resume failure */
  reset(fw);assert(!bm_install(fw,1));continue_fail_at=continue_count+2;
  assert(bm_remove()==-101&&bm.fatal&&bm.stopped&&!bm.attached); /* same while clearing the slot */
 }
 assert(bm_find(0x14000000)&&bm_find(0x14200000)==NULL);
 puts("PASS: production mount hook profiles, guards, stopped writes, rollback, retained slots, orphan recovery and reuse, slot reuse after Quit, detach races and resume failures");return 0;
}
