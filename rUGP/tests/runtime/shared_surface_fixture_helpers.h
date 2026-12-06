/* Independent pixel oracle shared by the PF ordinary and special fixtures. */
static int filled(const BYTE *p,size_t n,BYTE value) {
    for(size_t i=0;i<n;i++)if(p[i]!=value)return 0;
    return 1;
}
static BYTE expected_channel(const BYTE *s,unsigned channel,int compose) {
    unsigned a=((unsigned)s[3]*128+127)/255;
    if(!compose)return a ? (channel==3 ? (BYTE)a : s[channel]) : 0;
    if(channel==3)return (BYTE)(a>90?a:90);
    if(a==128)return s[channel];
    int product=((int)s[channel]-90)*(int)a;
    return (BYTE)(90+(product>=0 ? product/128 : -((-product+127)/128)));
}
