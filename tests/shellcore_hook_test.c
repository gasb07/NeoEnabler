/* Host-only Pro-profile and stopped-write regressions. */
#define NEO_SHELLCORE_TEST
#include <assert.h>
#include <stdint.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <signal.h>
#include <sys/types.h>
#include "../src/pro_firmware.h"
#define CTL_KERN 1
#define KERN_PROC 14
#define KERN_PROC_PROC 8
#define BASE 0x10000000ULL
struct kinfo_proc {int ki_structsize;pid_t ki_pid;char ki_stat;char ki_comm[20];};
typedef struct {uint64_t mapbase,mapsize,textsize,eh_frame,eh_frame_size;} dynlib_obj_t;
static unsigned char memory[0x2400000];
static uint32_t firmware;
static int state,permission,writes,stops,continues,timeout_stop,change_on_stop,partial_call;
static uintptr_t site,frame,cave;
static unsigned char *at(uintptr_t address,size_t n){
 assert(address>=BASE&&address-BASE<=sizeof memory&&n<=sizeof memory-(address-BASE));
 return memory+(address-BASE);
}
static int fw_query(const char *name,void *out,size_t *size,const void *in,size_t n){
 assert(!strcmp(name,"machdep.upd_version")&&!in&&!n&&*size==4);
 memcpy(out,&firmware,4);return 0;
}
#define NEO_FW_SYSCTL fw_query
static int sysctl(const int *m,unsigned count,void *out,size_t *size,const void *in,size_t n){
 assert(count==4&&m[2]==KERN_PROC_PROC&&!in&&!n);
 if(!out){*size=sizeof(struct kinfo_proc);return 0;}
 struct kinfo_proc k={.ki_structsize=sizeof k,.ki_pid=42,.ki_stat=(char)state};
 strcpy(k.ki_comm,"SceShellCore");assert(*size>=sizeof k);memcpy(out,&k,sizeof k);*size=sizeof k;return 0;
}
static int kernel_dynlib_obj(pid_t pid,unsigned handle,dynlib_obj_t *out){
 assert(pid==42&&!handle);*out=(dynlib_obj_t){.mapbase=BASE,.mapsize=sizeof memory,.eh_frame=frame,.eh_frame_size=0x12000};return 0;
}
static int kernel_proc_copyout(pid_t pid,uintptr_t address,void *out,size_t n){assert(pid==42);memcpy(out,at(address,n),n);return 0;}
static int kernel_proc_copyin(pid_t pid,const void *in,uintptr_t address,size_t n){
 assert(pid==42&&state==4);writes++;
 if(partial_call&&address==site&&n==5){partial_call--;memcpy(at(address,n),in,2);return -1;}
 memcpy(at(address,n),in,n);return 0;
}
static int kernel_get_vmem_protection(pid_t pid,uintptr_t address,size_t n){assert(pid==42&&!(address&0x3fff)&&n==0x4000);return permission;}
static int kernel_dynlib_handle(pid_t pid,const char *name,uint32_t *out){assert(pid==42&&!strcmp(name,"libkernel_sys.sprx"));*out=99;return 0;}
static intptr_t kernel_dynlib_dlsym(pid_t pid,uint32_t handle,const char *name){assert(pid==42&&handle==99&&!strcmp(name,"printf"));return 0;}
static int mock_kill(pid_t pid,int sig){
 assert(pid==42);
 if(sig==SIGSTOP){stops++;if(!timeout_stop)state=4;if(change_on_stop)*at(site-1,1)^=1;return 0;}
 assert(sig==SIGCONT);continues++;state=2;return 0;
}
static int mock_usleep(unsigned n){(void)n;return 0;}
#define kill mock_kill
#define usleep mock_usleep
#include "../src/shellcore_hook.h"
/* The cave is the tail of the ShellCore eh_frame, so a clean boot has unwind records there, not zeros.
 * First bytes of the cave in the 13.60 ShellCore. */
static const unsigned char unwind[]={0xff,0x41,0x0e,0x10,0x86,0x02,0x43,0x0d,0x06,0x43,0x83,0x04,0x8e,0x03,0x02,0x97};
static void reset(const pro_profile *p){
 memset(memory,0,sizeof memory);firmware=(uint32_t)p->firmware<<16;fw_cached_raw=0;
 state=2;permission=7;writes=stops=continues=timeout_stop=change_on_stop=partial_call=hook_fatal=0;
 site=BASE+p->site;frame=BASE+0x2200000;cave=frame+0x12000-CAVE_SIZE;
 for(unsigned i=0;i<0x12000;i++)*at(frame+i,1)=unwind[i%sizeof unwind];
 memcpy(at(site-16,16),p->before,16);memcpy(at(site+5,3),p->after,3);
 unsigned char call[5]={0xe8};int32_t displacement=(int32_t)(frame+0x100-site-5);
 memcpy(call+1,&displacement,4);memcpy(at(site,5),call,5);
}
/* ShellCore whose call is not at the profile address: the 13.x code around the call, somewhere else. */
static void move_call(const pro_profile *p){
 static const unsigned char code[]={0x49,0x8b,0x55,0x10,0x48,0x8b,0xbd,1,2,3,4,0x48,0x8b,0x8d,5,6,7,8,0x48,0x8d,0x75,0xb0,0xe8,0,0,0,0,0x41,0x89,0xc6};
 reset(p);memset(at(site-16,24),0,24);site=BASE+0x1234567;memcpy(at(site-22,sizeof code),code,sizeof code);
 int32_t displacement=(int32_t)(frame+0x100-site-5);memcpy(at(site+1,4),&displacement,4);search_pid=-1;
}
int main(void){
 assert(sizeof pro_profiles/sizeof pro_profiles[0]==64);
 assert(pro_find(0x1300)->attribute==0x214);
 assert(pro_find(0x860)->gpu_query==0x4068ae01&&pro_find(0x900)->gpu_query==0x406cae01);
 assert(!pro_find(0x404)&&!pro_find(0x1443));
 assert(pro_find(0x1400)==pro_find(0x1442)&&pro_find(0x1440)->firmware==0x1442&&pro_find(0x1360)->firmware==0x1360);
 for(unsigned i=0;i<sizeof pro_profiles/sizeof pro_profiles[0];i++){
  const pro_profile *p=&pro_profiles[i];shell_t s;
  reset(p);assert(hook_state(&s)==HOOK_OFF&&s.attr_off==p->attribute&&s.four_args==p->four_args);
  assert(!hook_set(1)&&hook_state(&s)==HOOK_ON&&stops==1&&continues==1);
  assert(!hook_set(0)&&hook_state(&s)==HOOK_OFF&&state==2);
  reset(p);*at(site-1,1)^=1;assert(hook_set(1)==3&&!writes&&!stops);
  reset(p);*at(site+5,1)^=1;assert(hook_set(1)==3&&!writes&&!stops);
  reset(p);permission=5;assert(hook_set(1)==3&&!writes&&!stops);
  /* Only the cave and the call are written. */
  reset(p);assert(!hook_set(1)&&*at(cave-1,1)==unwind[(0x12000-CAVE_SIZE-1)%sizeof unwind]);
  assert(*at(cave+sizeof shim_code,1)==unwind[(0x12000-CAVE_SIZE+sizeof shim_code)%sizeof unwind]);
  reset(p);state=4;assert(hook_set(1)==5&&!writes&&!continues);
  reset(p);timeout_stop=1;assert(hook_set(1)==5&&!writes&&continues==1);
  reset(p);change_on_stop=1;assert(hook_set(1)==6&&!writes&&state==2);
  reset(p);partial_call=1;assert(hook_set(1)==7&&hook_state(&s)==HOOK_OFF&&state==2);
  reset(p);partial_call=2;assert(hook_set(1)==7&&hook_fatal&&state==2);
  assert(hook_state(&s)==HOOK_FATAL&&hook_set(1)==10);
  /* A v3 shim of another build: other code, same data layout, possibly at another offset. */
  reset(p);assert(!hook_set(1));*at(cave,1)^=1;
  assert(hook_state(&s)==HOOK_OLD&&!hook_set(1)&&hook_state(&s)==HOOK_ON);
  reset(p);assert(!hook_set(1));
  {unsigned char moved[sizeof shim_code];memcpy(moved,at(cave,sizeof moved),sizeof moved);memcpy(at(cave+16,sizeof moved),moved,sizeof moved);}
  assert(hook_state(&s)==HOOK_OLD&&!hook_set(0)&&hook_state(&s)==HOOK_OFF&&s.target==frame+0x100);
  /* Unknown code behind the call is never replaced. */
  reset(p);assert(!hook_set(1));*at(cave+SHIM_MAGIC,1)^=1;writes=stops=0;
  assert(hook_set(1)==3&&!writes&&!stops&&hook_state(&s)==HOOK_BAD_CAVE);
  reset(p);assert(!hook_set(1));*at(cave+SHIM_ATTR_OFF,1)^=1;
  assert(hook_state(&s)==HOOK_OLD); /* replace the shim with the corrected offset */
  assert(!hook_set(1)&&hook_state(&s)==HOOK_ON);
  reset(p);assert(!hook_set(1));*at(cave+SHIM_FOUR_ARGS,1)^=1;
  assert(hook_state(&s)==HOOK_OLD);
  assert(!hook_set(0)&&hook_state(&s)==HOOK_OFF);
 }
 /* The call site is searched only when the profile address does not match, and the same guards apply. */
 const pro_profile *p=pro_find(0x1300);shell_t s;
 move_call(p);assert(hook_state(&s)==HOOK_OFF&&s.searched&&s.site==site&&s.attr_off==p->attribute&&s.four_args==1);
 assert(!hook_set(1)&&hook_state(&s)==HOOK_ON&&!hook_set(0)&&hook_state(&s)==HOOK_OFF&&s.target==frame+0x100);
 move_call(p);permission=5;assert(hook_set(1)==3&&!writes&&!stops);
 move_call(p);*at(site,1)=0x90;assert(hook_set(1)==3&&!writes&&!stops&&hook_state(&s)==HOOK_NO_SITE);
 reset(p);search_pid=-1;assert(hook_state(&s)==HOOK_OFF&&!s.searched&&search_pid==-1);
 /* ShellCore changes after the stop: refused without a search while it is stopped. */
 reset(p);change_on_stop=1;assert(hook_set(1)==6&&!writes&&state==2&&search_pid==-1);
 move_call(pro_find(0x320));assert(hook_set(1)==3&&!writes&&search_pid==-1); /* the patterns start at 4.00 */
 /* 14.42: the context of the real call differs from the profile where its bytes are not known. */
 {static const unsigned char code[]={0x49,0x8b,0x57,0x10,0x48,0x8b,0xbd,0x58,0xff,0xff,0xff,0x4c,0x8d,0x73,0x10,0x48,0x8d,0x75,0xb0,0x4c,0x89,0xf1};
  p=pro_find(0x1442);reset(p);memcpy(at(site-22,sizeof code),code,sizeof code);search_pid=-1;
  assert(hook_state(&s)==HOOK_OFF&&s.searched&&s.site==site&&s.attr_off==0x214&&s.four_args==1);
  assert(!hook_set(1)&&hook_state(&s)==HOOK_ON&&!hook_set(0)&&hook_state(&s)==HOOK_OFF);}
 puts("PASS: 64 Pro profiles, exact context, ATTRIBUTE/GPU ABI, stopped writes, ownership and rollback");
}
