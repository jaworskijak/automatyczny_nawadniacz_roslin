const int diodaCzerwona = D6, pompa = D7, diodaZielona = D8;

void setup() {
  pinMode(diodaCzerwona, OUTPUT);
  pinMode(pompa, OUTPUT);
  pinMode(diodaZielona, OUTPUT);
}

void loop() {
  int sensorValue = analogRead(A0);
  int percentagehumidity = map(sensorValue, 218, 677, 100, 0);
  if(percentagehumidity>70){
    digitalWrite(diodaZielona, HIGH);
    digitalWrite(pompa, LOW);
  }else{digitalWrite(diodaZielona, LOW);}
  if(percentagehumidity<40){
    digitalWrite(diodaCzerwona, HIGH);
    digitalWrite(pompa, HIGH);
  }else{digitalWrite(diodaCzerwona, LOW);}
}

