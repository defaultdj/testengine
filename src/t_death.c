// =============================================================================
//  t_death.c
// =============================================================================
#include "t_death.h"
#include "t_log.h"

void tdeath_close_windows(TInventory *bag, TDialogState *dialog,
                          TTrade *trade, TInteract *interact)
{
    if (bag && bag->open)       tinv_close(bag);
    if (dialog && dialog->open) tdialog_close(dialog);
    if (trade && trade->open)   ttrade_close(trade);

    if (interact)
    {
        interact->focused = -1;
        interact->prompt[0] = '\0';
    }

    TLOG_INFO("смерть: сумка, разговор и прилавок закрыты");
}
