import React from 'react';
// eslint-disable-next-line import/no-unresolved
import useBaseUrl from '@docusaurus/useBaseUrl';
import { Navbar } from '@swmansion/t-rex-ui';
import './styles.css';

export default function NavbarWrapper(props) {
  const titleImages = {
    light: useBaseUrl('/img/title.svg?v=12'),
    dark: useBaseUrl('/img/title-dark.svg?v=12'),
  };

  const heroImages = {
    logo: useBaseUrl('/img/logo-hero.svg'),
  };

  return (
    <Navbar
      useLandingLogoDualVariant={true}
      heroImages={heroImages}
      titleImages={titleImages}
      landingItems={[
        {
          'href': '/react-native-audio-api/docs',
          'label': 'Docs',
          'position': 'right',
          'aria-label': 'Documentation',
        },
      ]}
      {...props}
    >
      <button
        type="button"
        className="navbar__toggle"
        aria-label="Toggle navigation"
      >
        <span className="navbar__toggle-icon" />
      </button>
    </Navbar>
  );
}
