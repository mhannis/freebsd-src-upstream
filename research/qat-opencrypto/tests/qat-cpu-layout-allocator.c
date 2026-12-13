
#include <assert.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#define FREE 0
#define KERNEL 1
#define USER 2
#define CRYPTO 1
#define COMP 2
#define ASYM 3
#define SYM 4
#define USED 5
#define ADF_CFG_RESP_POLL 1
#define ADF_CFG_RESP_EPOLL 2
#define ADF_CFG_STATIC_CONF_IRQ 0
#define ADF_CFG_STATIC_CONF_POLL 1
#define ADF_CFG_MAX_STR_LEN 64
#define ADF_KERNEL_SEC "KERNEL"
#define ADF_KERNEL_SAL_SEC "KERNEL_QAT"
#define pr_err(...) ((void)0)
#define CPU_ZERO(p) (*(p)=0)
#define CPU_COPY(a,b) (*(b)=*(a))
static unsigned ncpus=4;
static int cpuids[16]={0,2,5,9};
#define num_online_cpus() ncpus
#define CPU_FOREACH(cpu) for (unsigned ci=0;ci<ncpus && ((cpu)=cpuids[ci],1);ci++)
#define CPU_FIRST() cpuids[0]
struct adf_cfg_instance {
    int stype,bundle,polling_mode,asym_tx,asym_rx,sym_tx,sym_rx,dc_tx,dc_rx;
    uint64_t affinity_mask; char name[64];
};
struct adf_cfg_bundle {
    int number,type,polling_mode,section_index,max_section;
    uint64_t affinity_mask; char sections[8][64];
};
struct adf_cfg_device {
    int bundle_num,instance_index;
    struct adf_cfg_bundle *bundles[16];
    struct adf_cfg_instance *instances[128];
};
bool adf_cfg_is_free(struct adf_cfg_bundle *);
int adf_cfg_get_kernel_ring_pairs_from_bundle(struct adf_cfg_bundle *,
    struct adf_cfg_instance *,const char *,struct adf_cfg_instance *);
static bool
adf_cfg_is_interrupt_mode(struct adf_cfg_bundle *bundle)
{
	return (bundle->polling_mode == ADF_CFG_RESP_EPOLL) ||
	    (bundle->type == KERNEL &&
	     (bundle->polling_mode != ADF_CFG_RESP_POLL));
}

bool
adf_cfg_is_free(struct adf_cfg_bundle *bundle)
{
	return bundle->type == FREE;
}

static int
adf_cfg_assign_ring_pairs(struct adf_cfg_bundle *bundle,
				   struct adf_cfg_instance *inst,
				   const char *process_name,
				   struct adf_cfg_instance *bundle_inst,
				   bool mixed_kernel)
{
	if (bundle->section_index >= bundle->max_section)
		return ENOSPC;
	if (inst->polling_mode == ADF_CFG_RESP_POLL &&
	    adf_cfg_is_interrupt_mode(bundle) && !mixed_kernel) {
		pr_err("Trying to get ring pairs for a non-interrupt");
		pr_err(" bundle from an interrupt bundle\n");
		return EFAULT;
	}

	if (inst->stype != bundle_inst->stype) {
		pr_err("Got an instance of different type (cy/dc) than the");
		pr_err(" one request\n");
		return EFAULT;
	}

	if (strcmp(ADF_KERNEL_SEC, process_name) &&
	    strcmp(ADF_KERNEL_SAL_SEC, process_name) &&
	    inst->polling_mode != ADF_CFG_RESP_EPOLL &&
	    inst->polling_mode != ADF_CFG_RESP_POLL) {
		pr_err("User instance %s needs to be configured", inst->name);
		pr_err(" with IsPolled 1 or 2 for poll and epoll mode,");
		pr_err(" respectively\n");
		return EFAULT;
	}

	strlcpy(bundle->sections[bundle->section_index],
		process_name,
		ADF_CFG_MAX_STR_LEN);
	bundle->section_index++;

	if (adf_cfg_is_free(bundle)) {
		bundle->polling_mode = inst->polling_mode;
		bundle->type = (!strcmp(ADF_KERNEL_SEC, process_name) ||
				!strcmp(ADF_KERNEL_SAL_SEC, process_name)) ?
		    KERNEL :
		    USER;
		if (adf_cfg_is_interrupt_mode(bundle)) {
			CPU_ZERO(&bundle->affinity_mask);
			CPU_COPY(&inst->affinity_mask, &bundle->affinity_mask);
		}
	}

	/* The first IRQ instance owns bank affinity, even if polling came first. */
	if (mixed_kernel && inst->polling_mode == ADF_CFG_STATIC_CONF_IRQ) {
		bundle->polling_mode = inst->polling_mode;
		CPU_COPY(&inst->affinity_mask, &bundle->affinity_mask);
	}

	switch (inst->stype) {
	case CRYPTO:
		inst->asym_tx = bundle_inst->asym_tx;
		inst->asym_rx = bundle_inst->asym_rx;
		inst->sym_tx = bundle_inst->sym_tx;
		inst->sym_rx = bundle_inst->sym_rx;
		break;
	case COMP:
		inst->dc_tx = bundle_inst->dc_tx;
		inst->dc_rx = bundle_inst->dc_rx;
		break;
	case ASYM:
		inst->asym_tx = bundle_inst->asym_tx;
		inst->asym_rx = bundle_inst->asym_rx;
		break;
	case SYM:
		inst->sym_tx = bundle_inst->sym_tx;
		inst->sym_rx = bundle_inst->sym_rx;
		break;
	default:
		/* unknown service type of instance */
		pr_err("1 Unknown service type %d of instance\n", inst->stype);
	}

	/* mark it as used */
	bundle_inst->stype = USED;

	inst->bundle = bundle->number;

	return 0;
}

int
adf_cfg_get_ring_pairs_from_bundle(struct adf_cfg_bundle *bundle,
    struct adf_cfg_instance *inst, const char *process_name,
    struct adf_cfg_instance *bundle_inst)
{
    return adf_cfg_assign_ring_pairs(bundle, inst, process_name, bundle_inst,
        false);
}

int
adf_cfg_get_kernel_ring_pairs_from_bundle(struct adf_cfg_bundle *bundle,
    struct adf_cfg_instance *inst, const char *process_name,
    struct adf_cfg_instance *bundle_inst)
{
    if (strcmp(process_name, ADF_KERNEL_SAL_SEC) != 0 ||
        (bundle->type != FREE && bundle->type != KERNEL) ||
        bundle_inst->bundle != bundle->number ||
        (inst->polling_mode != ADF_CFG_STATIC_CONF_IRQ &&
         inst->polling_mode != ADF_CFG_RESP_POLL))
        return EINVAL;
    return adf_cfg_assign_ring_pairs(bundle, inst, process_name, bundle_inst,
        true);
}

static int
adf_cfg_cpu_id(unsigned int ordinal)
{
    int cpu;

    ordinal %= num_online_cpus();
    CPU_FOREACH(cpu) {
        if (ordinal-- == 0)
            return cpu;
    }
    return CPU_FIRST();
}

static int
adf_cfg_cpu_ring_pairs(struct adf_cfg_device *device,
    struct adf_cfg_instance *inst, const char *process_name)
{
    struct adf_cfg_bundle *bundle;
    struct adf_cfg_instance *slot;
    int b, i;
    bool reserved;
    bool irq = inst->polling_mode == ADF_CFG_STATIC_CONF_IRQ;

    if (inst->polling_mode != ADF_CFG_STATIC_CONF_IRQ &&
        inst->polling_mode != ADF_CFG_STATIC_CONF_POLL)
        return EINVAL;
    for (b = 0; b < device->bundle_num; b++) {
        bundle = device->bundles[b];
        if (bundle->type != FREE && (bundle->type != KERNEL ||
            strcmp(bundle->sections[0], process_name) != 0))
            continue;
        if (irq && bundle->type == KERNEL &&
            bundle->polling_mode == ADF_CFG_STATIC_CONF_IRQ)
            continue;
        reserved = false;
        for (i = 0; i < device->instance_index; i++) {
            slot = device->instances[i];
            if (slot->bundle != b || slot->stype != inst->stype)
                continue;
            /* Keep the first symmetric-capable pair for this bank's IRQ
             * instance, regardless of service enumeration order. */
            if (!irq && !reserved && (inst->stype == SYM ||
                inst->stype == CRYPTO) && (bundle->type == FREE ||
                bundle->polling_mode != ADF_CFG_STATIC_CONF_IRQ)) {
                reserved = true;
                continue;
            }
            return adf_cfg_get_kernel_ring_pairs_from_bundle(bundle,
                inst, process_name, slot);
        }
    }
    return ENOSPC;
}


static struct adf_cfg_bundle banks[16];
static struct adf_cfg_instance slots[128];
static unsigned occupied[16],irqbanks;
static void init(struct adf_cfg_device *dev,int count,int svc,int dc) {
    memset(dev,0,sizeof(*dev));memset(banks,0,sizeof(banks));memset(slots,0,sizeof(slots));
    memset(occupied,0,sizeof(occupied));irqbanks=0;dev->bundle_num=count;
    for(int b=0;b<count;b++) {
        banks[b].number=b;banks[b].max_section=8;banks[b].polling_mode=-1;
        banks[b].affinity_mask=~0ULL;dev->bundles[b]=&banks[b];
        /* A combined crypto instance owns two request/completion pairs. */
        int cycount=svc==CRYPTO?(dc?2:4):(dc?4:8);
        for(int i=0;i<cycount;i++) {
            struct adf_cfg_instance *s=&slots[dev->instance_index];
            dev->instances[dev->instance_index++]=s;s->stype=svc;s->bundle=b;
            s->sym_tx=i+(svc==CRYPTO?cycount:0);s->sym_rx=s->sym_tx+8;
            s->asym_tx=i;s->asym_rx=i+8;
        }
        if(dc)for(int i=0;i<(svc==CRYPTO?2:4);i++) {
            struct adf_cfg_instance *s=&slots[dev->instance_index];
            dev->instances[dev->instance_index++]=s;s->stype=COMP;s->bundle=b;
            s->dc_tx=(svc==CRYPTO?6:4)+i;s->dc_rx=s->dc_tx+8;
        }
    }
}
static int alloc(struct adf_cfg_device *dev,int svc,int mode,int cpu) {
    struct adf_cfg_instance inst={.stype=svc,.polling_mode=mode,.affinity_mask=1ULL<<cpu};
    int r=adf_cfg_cpu_ring_pairs(dev,&inst,ADF_KERNEL_SAL_SEC);
    if(r)return r;
    unsigned mask=svc==COMP?1u<<inst.dc_tx:svc==SYM?1u<<inst.sym_tx:
        svc==ASYM?1u<<inst.asym_tx:(1u<<inst.sym_tx)|(1u<<inst.asym_tx);
    assert(!(occupied[inst.bundle]&mask));occupied[inst.bundle]|=mask;
    if(mode==0) {
        assert(!(irqbanks&(1u<<inst.bundle)));irqbanks|=1u<<inst.bundle;
        assert(banks[inst.bundle].affinity_mask==(1ULL<<cpu));
    }
    return 0;
}
int main(void) {
    struct adf_cfg_device dev;
    unsigned cases=0;
    for(unsigned i=0;i<40;i++)assert(adf_cfg_cpu_id(i)==cpuids[i%4]);
    for(int svc=CRYPTO;svc<=SYM;svc++) {
        if(svc==COMP)continue;
        for(int dc=0;dc<=1;dc++)for(int n=1;n<=16;n*=2)for(int order=0;order<2;order++) {
            if(svc==ASYM && n!=1)continue;
            int irqcount=svc==ASYM?0:n; /* Native asym-only profile remains polled. */
            init(&dev,16,svc,dc);
            if(dc)for(int i=0;i<2;i++)assert(alloc(&dev,COMP,1,i)==0);
            if(order)for(int i=0;i<6;i++)assert(alloc(&dev,svc,1,i)==0);
            for(int i=0;i<irqcount;i++)assert(alloc(&dev,svc,0,i)==0);
            if(!order)for(int i=0;i<6;i++)assert(alloc(&dev,svc,1,i)==0);
            for(int i=0;i<irqcount;i++) {
                if(banks[i].affinity_mask!=(1ULL<<i))fprintf(stderr,"affinity mismatch svc=%d dc=%d n=%d order=%d bank=%d\n",svc,dc,n,order,i);
                assert(banks[i].affinity_mask==(1ULL<<i));
            }
            if(irqcount==16)assert(alloc(&dev,svc,0,0)==ENOSPC);
            cases++;
        }
    }
    init(&dev,1,SYM,0);
    for(int i=0;i<7;i++)assert(alloc(&dev,SYM,1,0)==0);
    assert(alloc(&dev,SYM,1,0)==ENOSPC);
    init(&dev,1,SYM,0);banks[0].type=USER;
    assert(alloc(&dev,SYM,0,0)==ENOSPC);
    init(&dev,1,SYM,0);banks[0].max_section=0;
    assert(alloc(&dev,SYM,0,0)==ENOSPC);
    init(&dev,1,SYM,0);
    struct adf_cfg_instance bad={.stype=SYM,.polling_mode=2};
    assert(adf_cfg_cpu_ring_pairs(&dev,&bad,ADF_KERNEL_SAL_SEC)==EINVAL);
    bad.polling_mode=0;
    assert(adf_cfg_get_kernel_ring_pairs_from_bundle(&banks[0],&bad,"USER",&slots[0])==EINVAL);
    /* Legacy wrapper still rejects a polling ring in an IRQ bank. */
    banks[0].type=KERNEL;banks[0].polling_mode=0;bad.polling_mode=1;
    assert(adf_cfg_get_ring_pairs_from_bundle(&banks[0],&bad,ADF_KERNEL_SAL_SEC,&slots[0])==EFAULT);
    printf("PASS: %u service/count/order layouts; sparse CPU selection; ring uniqueness; affinity preservation; exhaustion; user isolation; legacy rejection\n",cases);
}
