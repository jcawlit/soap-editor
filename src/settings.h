/* settings.h — persistent editor preferences (~/.config/soap/settings.conf)
 * and the :theme and :set commands. */
#ifndef SOAP_SETTINGS_H
#define SOAP_SETTINGS_H

#include "commands.h"
#include "soap.h"

void settings_init(SoapEditor *ed);    /* defaults: relnum=1, tab_width=4 */
void settings_load(SoapEditor *ed);    /* silent no-op if file is absent */
int settings_save(const SoapEditor *ed);

int cmd_theme(SoapEditor *ed, const CmdArgs *a);
int cmd_set(SoapEditor *ed, const CmdArgs *a);

#endif
