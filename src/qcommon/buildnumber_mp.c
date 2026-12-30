#include "buildnumber.h"
#include <stdio.h>

static char buildnumbuf[128];

char *getBuildNumber(void)
{

    sprintf(buildnumbuf, "%d %s", BUILD_NUMBER, __TIMESTAMP__);
    return buildnumbuf;
}

int getBuildNumberAsInt(void)
{
    return BUILD_NUMBER;
}
