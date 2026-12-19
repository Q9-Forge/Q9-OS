#pragma once
#include <wolfssl/wolfcrypt/ecc.h>
#include <wolfssl/wolfcrypt/asn_public.h>
#include <wolfssl/wolfcrypt/random.h>
#include "q9io_abi.h"
#include "wire.h"

#define CLIENT_KEY "/dd/SYS/sshclient.der"
static const byte algorithm[]="ecdsa-sha2-nistp256";
static struct {
    byte der[256],blob[104];
    unsigned size;
} identity;

static void clear_identity(void)
{
    volatile byte *p=(volatile byte *)&identity;
    for(unsigned i=0;i<sizeof identity;i++) p[i]=0;
}

static int public_blob(ecc_key *key)
{
    byte *b=identity.blob;
    word32 n=65;
    put(b,19);memcpy(b+4,algorithm,19);
    put(b+23,8);memcpy(b+27,"nistp256",8);
    put(b+35,65);
    return wc_ecc_export_x963(key,b+39,&n) || n!=65 || b[39]!=4;
}

static int load_identity(void)
{
    int f=q9_open(CLIENT_KEY,Q9_READ);
    if(f<0) return -1;
    unsigned n=0;
    int bad=q9_getstat(f,Q9A_SS_SIZE,&n) || !n || n>sizeof identity.der ||
            q9_read(f,identity.der,n)!=(int)n;
    if(q9_close(f) || bad) return -1;
    ecc_key key;
    word32 idx=0;
    if(wc_ecc_init(&key)) return -1;
    bad=wc_EccPrivateKeyDecode(identity.der,&idx,&key,n) || idx!=n ||
        key.dp->id!=ECC_SECP256R1 || public_blob(&key);
    wc_ecc_free(&key);
    if(!bad) identity.size=n;
    return bad;
}

static int generate_identity(void)
{
    WC_RNG rng;
    ecc_key key;
    if(wc_InitRng(&rng)) return -1;
    int rc=-1;
    if(!wc_ecc_init(&key)) {
        if(!wc_ecc_make_key_ex(&rng,32,&key,ECC_SECP256R1))
            rc=wc_EccKeyToDer(&key,identity.der,sizeof identity.der);
        wc_ecc_free(&key);
    }
    wc_FreeRng(&rng);
    if(rc<=0 || (unsigned)rc>sizeof identity.der) return -1;
    int f=q9_create(CLIENT_KEY,Q9_WRITE|Q9A_MODE_EXCL,3);
    if(f<0) return -1;
    int ok=q9_write(f,identity.der,rc)==rc;
    if(q9_close(f) || !ok) { q9_delete(CLIENT_KEY,0);return -1; }
    clear_identity();
    return 0;
}

int q9_ssh_identity(int generate)
{
    if(wolfSSH_Init()) return Q9_ERR_NOTRDY;
    byte encoded[145];
    word32 n=sizeof encoded-1;
    int bad=(generate && generate_identity()) || load_identity() ||
        Base64_Encode_NoNl(identity.blob,sizeof identity.blob,encoded,&n);
    clear_identity();
    wolfSSH_Cleanup();
    if(bad) {
        q9_putln(2,"SSH client key unavailable (keygen requires a new file)");
        return Q9_ERR_NOTRDY;
    }
    encoded[n]=0;
    q9_puts(1,(const char *)algorithm);q9_puts(1," ");
    q9_putln(1,(const char *)encoded);
    return 0;
}
