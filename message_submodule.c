#include <stdio.h>      //Provides printf(), sscanf(), and snprintf().
#include <libpynq.h>    //Provides UART, switchbox, and display functions.
#include <stdint.h>     //Provides fixed-size integer types such as uint8_t.
#include <string.h>     //Provides string functions.

int main(void)
{
    pynq_init();  //Initializes the PYNQ hardware and libpynq.

    display_t display;  //Creates the LCD display structure.
    display_init(&display);  //Initializes the LCD first because it also uses the switchbox.

    FontxFile font[2];  //Creates space for the LCD font.
    InitFontx(font, "../../fonts/ILGH16XB.FNT", "");  //Loads the font file.
    displaySetFontDirection(&display, TEXT_DIRECTION0);  //Sets normal horizontal text direction.

    switchbox_set_pin(IO_AR4, SWB_UART0_RX);  //AR4 receives the JSON message from the Mainframe through UART0.
    switchbox_set_pin(IO_AR3, SWB_UART1_TX);  //AR3 sends the processed data to the Tracking Submodule through UART1.

    uart_init(UART0);  //Initializes UART0 for receiving from the Mainframe.
    uart_init(UART1);  //Initializes UART1 for sending to Tracking.

    uart_reset_fifos(UART0);  //Clears old data from UART0.
    uart_reset_fifos(UART1);  //Clears old data from UART1.

    char input[600];  //Stores the complete received JSON.
    char id[32];  //Stores the ID.
    char payload[256];  //Stores the payload.
    long long timestamp;  //Stores the timestamp.
    float x;  //Stores the X-coordinate.
    float y;  //Stores the Y-coordinate.

    printf("Waiting for the mainframe...\n");  //Shows that the program is waiting for data.

    while (1)
    {
        int i = 0;  //Position inside the input array.
        int brackets = 0;  //Counts opening and closing curly brackets.
        int start = 0;  //Becomes 1 after the first '{' is received.
        int complete = 0;  //Becomes 1 when the complete JSON is received.

        while (i < 599)
        {
            char c = uart_recv(UART0);  //Receives one character from the Mainframe.

            if (start == 0)
            {
                if (c != '{') continue;  //Ignores characters until the JSON starts.
                start = 1;  //Marks that the JSON has started.
            }

            input[i++] = c;  //Stores the received character and moves to the next position.

            if (c == '{') brackets++;  //Increases the bracket counter.
            if (c == '}') brackets--;  //Decreases the bracket counter.

            if (start && brackets == 0)
            {
                input[i] = '\0';  //Marks the end of the JSON string.
                complete = 1;  //Marks that the complete JSON has been received.
                break;
            }
        }

        if (!complete) continue;  //Skips the message if the complete JSON was not received.

        int parsed = sscanf(input, " { \"ping\" : { \"id\" : \"%31[^\"]\" , \"timestamp_ms\" : %lld , \"payload\" : \"%255[^\"]\" } , \"coordinates\" : { \"X\" : %f , \"Y\" : %f } } ", id, &timestamp, payload, &x, &y);  //Extracts ID, timestamp, payload, X, and Y.

        if (parsed != 5) continue;  //Skips the JSON if all five values were not extracted correctly.

        printf("Message: %s | Timestamp: %lld | X: %.2f | Y: %.2f\n", payload, timestamp, x, y);  //Prints the received values for checking.

        char data_text[400];  //Stores the packet that will be sent to Tracking.

        snprintf(data_text, sizeof(data_text), "%lld,%s,%.2f,%.2f", timestamp, payload, x, y);  //Creates timestamp,payload,X,Y.

        for (int j = 0; data_text[j] != '\0'; j++)
        {
            uart_send(UART1, (uint8_t)data_text[j]);  //Sends one byte at a time to Tracking.
        }

        //UART sends each byte on the physical line as:
        //Idle -> Start bit (0) -> 8 data bits -> Stop bit (1).

        char line1[80];  //Stores the message line for the LCD.
        char line2[50];  //Stores the timestamp line for the LCD.
        char line3[40];  //Stores the X-coordinate line for the LCD.
        char line4[40];  //Stores the Y-coordinate line for the LCD.

        snprintf(line1, sizeof(line1), "Message: %.18s", payload);  //Creates the message line.
        snprintf(line2, sizeof(line2), "Timestamp: %lld", timestamp);  //Creates the timestamp line.
        snprintf(line3, sizeof(line3), "X: %.2f", x);  //Creates the X-coordinate line.
        snprintf(line4, sizeof(line4), "Y: %.2f", y);  //Creates the Y-coordinate line.

        displayFillScreen(&display, RGB_BLACK);  //Clears the previous LCD contents.

        displayDrawString(&display, font, 5, 30, (uint8_t *)line1, RGB_WHITE);  //Displays the message.
        displayDrawString(&display, font, 5, 65, (uint8_t *)line2, RGB_WHITE);  //Displays the timestamp.
        displayDrawString(&display, font, 5, 100, (uint8_t *)line3, RGB_WHITE);  //Displays X.
        displayDrawString(&display, font, 5, 135, (uint8_t *)line4, RGB_WHITE);  //Displays Y.
    }

    return 0;
}